// SDL-Testclient für Q9 Frame: Fenstermodus mit Toolbar (Connect/Trennen/2x/Screenshot).
#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include "net.h"
#include "protocol.h"
#include "framebuffer.h"
#include "udp_scan.h"

const int TOOLBAR_HEIGHT = 32;
const int STATUS_HEIGHT = 22;
const int DEFAULT_W = 640, DEFAULT_H = 480;
// macOS-Systemschriften (kein Fontbundling, daher nicht portabel).
const char* TOOLTIP_FONT_PATH = "/System/Library/Fonts/Supplemental/Arial.ttf";
const char* TITLE_FONT_PATH = "/System/Library/Fonts/Supplemental/Skia.ttf";
// Optionales Startbild statt des programmatischen Q9-Platzhalters. Wenn die
// Datei fehlt, wird einfach weiter das gezeichnete Logo verwendet.
const char* PLACEHOLDER_IMAGE_PATH = "placeholder.png";

enum ConnState { STATE_DISCONNECTED, STATE_CONNECTING, STATE_CONNECTED, STATE_ERROR };
enum ButtonId { BTN_CONNECT, BTN_DISCONNECT, BTN_ZOOM, BTN_SHOT, BTN_FULLSCREEN, BTN_COUNT };
const char* BUTTON_LABELS[BTN_COUNT] = {"Connect", "Disconnect", "2x Zoom", "Screenshot", "Fullscreen (Cmd+F)"};

static void fill_circle(SDL_Renderer* ren, int cx, int cy, int r) {
    for (int dy = -r; dy <= r; ++dy) {
        int dx = (int)sqrt((double)(r*r - dy*dy));
        SDL_RenderDrawLine(ren, cx-dx, cy+dy, cx+dx, cy+dy);
    }
}

static void fill_triangle_right(SDL_Renderer* ren, int x, int y, int w, int h) {
    for (int i = 0; i < w; ++i) {
        int half = (h/2) * (w - i) / w;
        SDL_RenderDrawLine(ren, x+i, y+h/2-half, x+i, y+h/2+half);
    }
}

// Rendert Text einmalig an Position (x,y). Fuer haeufig wechselnden Text (z.B.
// Statuszeile) bewusst pro Aufruf neu gerendert statt gecacht - einfacher, und
// bei kurzen Strings performant genug.
static void render_text(SDL_Renderer* ren, TTF_Font* font, const char* text, int x, int y, SDL_Color color) {
    if (!font) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text, color);
    if (!surf) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(ren, surf);
    SDL_Rect dst = {x, y, surf->w, surf->h};
    SDL_FreeSurface(surf);
    if (t) { SDL_RenderCopy(ren, t, NULL, &dst); SDL_DestroyTexture(t); }
}

static void setup_buttons(SDL_Rect buttons[]) {
    int x = 6, y = 2, s = 28, gap = 6;
    for (int i = 0; i < BTN_COUNT; ++i) {
        buttons[i] = {x, y, s, s};
        x += s + gap;
    }
}

static void draw_toolbar(SDL_Renderer* ren, int win_w, SDL_Rect buttons[], ConnState state, bool zoom2x, bool server_available) {
    SDL_SetRenderDrawColor(ren, 40, 40, 40, 255);
    SDL_Rect bar = {0, 0, win_w, TOOLBAR_HEIGHT};
    SDL_RenderFillRect(ren, &bar);

    // Connect: gelb waehrend Verbindungsaufbau, gruen wenn Server gefunden,
    // grau wenn keiner da, gedimmt wenn schon verbunden
    if (state == STATE_CONNECTING) {
        SDL_SetRenderDrawColor(ren, 200, 170, 0, 255);
    } else if (state == STATE_CONNECTED) {
        SDL_SetRenderDrawColor(ren, 60, 90, 60, 255);
    } else if (server_available) {
        SDL_SetRenderDrawColor(ren, 0, 150, 0, 255);
    } else {
        SDL_SetRenderDrawColor(ren, 70, 70, 70, 255);
    }
    SDL_RenderFillRect(ren, &buttons[BTN_CONNECT]);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    fill_triangle_right(ren, buttons[BTN_CONNECT].x + 8, buttons[BTN_CONNECT].y + 6, 12, 14);

    // Trennen: rot, weißes Stop-Quadrat
    SDL_SetRenderDrawColor(ren, state == STATE_CONNECTED ? 170 : 90, state == STATE_CONNECTED ? 0 : 60, state == STATE_CONNECTED ? 0 : 60, 255);
    SDL_RenderFillRect(ren, &buttons[BTN_DISCONNECT]);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    SDL_Rect stop_icon = {buttons[BTN_DISCONNECT].x + 9, buttons[BTN_DISCONNECT].y + 9, 10, 10};
    SDL_RenderFillRect(ren, &stop_icon);

    // 2x: blau (hell wenn aktiv), weißes Plus-Symbol
    SDL_SetRenderDrawColor(ren, zoom2x ? 90 : 55, zoom2x ? 130 : 75, zoom2x ? 230 : 130, 255);
    SDL_RenderFillRect(ren, &buttons[BTN_ZOOM]);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    SDL_Rect h_bar = {buttons[BTN_ZOOM].x + 6, buttons[BTN_ZOOM].y + 13, 16, 2};
    SDL_Rect v_bar = {buttons[BTN_ZOOM].x + 13, buttons[BTN_ZOOM].y + 6, 2, 16};
    SDL_RenderFillRect(ren, &h_bar);
    SDL_RenderFillRect(ren, &v_bar);

    // Screenshot: grau, weißer Kamera-Linsenkreis
    SDL_SetRenderDrawColor(ren, 90, 90, 90, 255);
    SDL_RenderFillRect(ren, &buttons[BTN_SHOT]);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    fill_circle(ren, buttons[BTN_SHOT].x + 14, buttons[BTN_SHOT].y + 14, 7);

    // Fullscreen: dunkeltuerkis, weisse Ecken (Vollbild-Symbol)
    SDL_SetRenderDrawColor(ren, 60, 120, 130, 255);
    SDL_RenderFillRect(ren, &buttons[BTN_FULLSCREEN]);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    {
        int bx = buttons[BTN_FULLSCREEN].x, by = buttons[BTN_FULLSCREEN].y;
        SDL_Rect c1 = {bx + 5,  by + 5,  6, 2}, c2 = {bx + 5,  by + 5,  2, 6};
        SDL_Rect c3 = {bx + 17, by + 5,  6, 2}, c4 = {bx + 21, by + 5,  2, 6};
        SDL_Rect c5 = {bx + 5,  by + 21, 6, 2}, c6 = {bx + 5,  by + 17, 2, 6};
        SDL_Rect c7 = {bx + 17, by + 21, 6, 2}, c8 = {bx + 21, by + 17, 2, 6};
        SDL_RenderFillRect(ren, &c1); SDL_RenderFillRect(ren, &c2);
        SDL_RenderFillRect(ren, &c3); SDL_RenderFillRect(ren, &c4);
        SDL_RenderFillRect(ren, &c5); SDL_RenderFillRect(ren, &c6);
        SDL_RenderFillRect(ren, &c7); SDL_RenderFillRect(ren, &c8);
    }
}

// Großes "Q9"-Platzhalterbild, solange nicht verbunden ist.
static void draw_placeholder(SDL_Renderer* ren, SDL_Rect area) {
    SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
    SDL_RenderFillRect(ren, &area);
    int cx = area.x + area.w / 2;
    int cy = area.y + area.h / 2;
    int r = (area.h < area.w ? area.h : area.w) / 4;
    if (r < 4) return;

    SDL_SetRenderDrawColor(ren, 70, 160, 70, 255);
    int qx = cx - r - r/2;
    fill_circle(ren, qx, cy, r);
    SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
    fill_circle(ren, qx, cy, r * 2 / 3);
    SDL_SetRenderDrawColor(ren, 70, 160, 70, 255);
    SDL_Rect tail = {qx, cy + r/3, r, r/3};
    SDL_RenderFillRect(ren, &tail);

    int nx = cx + r + r/2;
    fill_circle(ren, nx, cy - r/3, r * 2 / 3);
    SDL_Rect stem = {nx, cy - r/3, r/4 > 0 ? r/4 : 1, r};
    SDL_RenderFillRect(ren, &stem);
}

// Titel-Platzhalter "Q9 Frame" + Untertitel, solange nicht verbunden ist.
static void draw_title_placeholder(SDL_Renderer* ren, SDL_Rect area, TTF_Font* title_font, TTF_Font* subtitle_font) {
    SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
    SDL_RenderFillRect(ren, &area);

    const char* title = "Q9 Frame";
    const char* subtitle = "Framebuffer for Q9 Flex Emulator";
    const char* version = "Version 0.1 · July 2026";
    int tw = 0, th = 0, sw = 0, sh = 0, vw = 0, vh = 0;
    if (title_font) TTF_SizeUTF8(title_font, title, &tw, &th);
    if (subtitle_font) TTF_SizeUTF8(subtitle_font, subtitle, &sw, &sh);
    if (subtitle_font) TTF_SizeUTF8(subtitle_font, version, &vw, &vh);

    int gap = 20;          // Titel/Untertitel etwas weiter auseinander
    int shift_up = 30;     // Titel/Untertitel-Block etwas hoeher
    int version_gap = 70;  // Versionszeile etwas mehr tiefer, unabhaengig vom Block
    int title_block_h = th + gap + sh;
    int top = area.y + area.h / 2 - title_block_h / 2 - shift_up;

    render_text(ren, title_font, title, area.x + area.w / 2 - tw / 2, top, {70, 160, 70, 255});
    render_text(ren, subtitle_font, subtitle, area.x + area.w / 2 - sw / 2, top + th + gap, {150, 150, 150, 255});
    render_text(ren, subtitle_font, version, area.x + area.w / 2 - vw / 2, top + th + gap + sh + version_gap, {100, 100, 100, 255});
}

static inline uint8_t expand5(uint8_t v5) { return (uint8_t)((v5 << 3) | (v5 >> 2)); }
static inline uint8_t expand6(uint8_t v6) { return (uint8_t)((v6 << 2) | (v6 >> 4)); }
static inline uint8_t brighten(uint8_t v) { return (uint8_t)(v + (255 - v) / 3); } // Intensity-Bit

// Dekodiert ein einzelnes Pixel bei Spalte x einer Zeile gemaess info.mode.
// Indizierte Modi (1-8 bpp) schlagen ueber die CLUT nach, 16/24bpp-Modi direkt.
static void decode_pixel(const uint8_t* row, int x, int mode, const Q9ClutEntry* clut,
                          uint8_t* r, uint8_t* g, uint8_t* b) {
    *r = *g = *b = 0;
    switch (mode) {
        case Q9_VMODE_INDEXED1: {
            int idx = (row[x >> 3] >> (7 - (x & 7))) & 0x1;
            *r = clut[idx].r; *g = clut[idx].g; *b = clut[idx].b;
            break;
        }
        case Q9_VMODE_INDEXED2: {
            int idx = (row[x >> 2] >> (6 - 2 * (x & 3))) & 0x3;
            *r = clut[idx].r; *g = clut[idx].g; *b = clut[idx].b;
            break;
        }
        case Q9_VMODE_INDEXED4: {
            int idx = (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 0xF;
            *r = clut[idx].r; *g = clut[idx].g; *b = clut[idx].b;
            break;
        }
        case Q9_VMODE_INDEXED8: {
            int idx = row[x];
            *r = clut[idx].r; *g = clut[idx].g; *b = clut[idx].b;
            break;
        }
        case Q9_VMODE_RGB565: {
            uint16_t v = (row[x*2] << 8) | row[x*2+1]; // big-endian ueber die Leitung
            *r = expand5((v >> 11) & 0x1F);
            *g = expand6((v >> 5) & 0x3F);
            *b = expand5(v & 0x1F);
            break;
        }
        case Q9_VMODE_RGB555I: {
            uint16_t v = (row[x*2] << 8) | row[x*2+1];
            *r = expand5((v >> 10) & 0x1F);
            *g = expand5((v >> 5) & 0x1F);
            *b = expand5(v & 0x1F);
            if ((v >> 15) & 0x1) { *r = brighten(*r); *g = brighten(*g); *b = brighten(*b); }
            break;
        }
        case Q9_VMODE_RGB888: {
            *r = row[x*3]; *g = row[x*3+1]; *b = row[x*3+2];
            break;
        }
    }
}

// Wandelt den kompletten VRAM-Inhalt in ein RGBA32-Pixelarray (fuer FRAME_FULL).
static void convert_framebuffer(const Q9Framebuffer& fb, const Q9ClutEntry* clut, uint8_t* pixels) {
    const Q9VideoInfo& info = fb.info;
    for (int y = 0; y < info.height; ++y) {
        const uint8_t* row = fb.data + y * info.stride;
        uint8_t* out = pixels + (size_t)y * info.width * 4;
        for (int x = 0; x < info.width; ++x) {
            uint8_t r, g, b;
            decode_pixel(row, x, info.mode, clut, &r, &g, &b);
            out[x*4+0] = r; out[x*4+1] = g; out[x*4+2] = b; out[x*4+3] = 255;
        }
    }
}

// Wandelt nur ein Teilrechteck um (fuer FRAME_UPDATE) - vermeidet, bei jedem
// Dirty-Update den kompletten Frame neu zu konvertieren und hochzuladen.
static void convert_rect(const Q9Framebuffer& fb, const Q9ClutEntry* clut,
                          int rx, int ry, int rw, int rh, uint8_t* out) {
    const Q9VideoInfo& info = fb.info;
    for (int yy = 0; yy < rh; ++yy) {
        const uint8_t* row = fb.data + (ry + yy) * info.stride;
        uint8_t* out_row = out + (size_t)yy * rw * 4;
        for (int xx = 0; xx < rw; ++xx) {
            uint8_t r, g, b;
            decode_pixel(row, rx + xx, info.mode, clut, &r, &g, &b);
            out_row[xx*4+0] = r; out_row[xx*4+1] = g; out_row[xx*4+2] = b; out_row[xx*4+3] = 255;
        }
    }
}

// Bytes pro Pixel-Zeile fuer die gegebene Bit-Tiefe (Ceiling-Division fuer 1/2/4 bpp).
static size_t stride_for_bpp(int width, int bpp) {
    return ((size_t)width * bpp + 7) / 8;
}

static const char* mode_name(int mode) {
    switch (mode) {
        case Q9_VMODE_INDEXED1: return "INDEXED1";
        case Q9_VMODE_INDEXED2: return "INDEXED2";
        case Q9_VMODE_INDEXED4: return "INDEXED4";
        case Q9_VMODE_INDEXED8: return "INDEXED8";
        case Q9_VMODE_RGB565:   return "RGB565";
        case Q9_VMODE_RGB555I:  return "RGB555I";
        case Q9_VMODE_RGB888:   return "RGB888";
        default: return "?";
    }
}

static void take_screenshot(SDL_Renderer* ren, int w, int h) {
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surf) return;
    SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_RGBA32, surf->pixels, surf->pitch);
    time_t t = time(NULL);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char filename[128];
    strftime(filename, sizeof(filename), "q9frame_screenshot_%Y%m%d_%H%M%S.bmp", &tmv);
    const char* home = getenv("HOME");
    char path[512];
    snprintf(path, sizeof(path), "%s/Desktop/%s", home ? home : ".", filename);
    SDL_SaveBMP(surf, path);
    printf("Screenshot saved: %s\n", path);
    SDL_FreeSurface(surf);
}

static void send_mouse_event(int sock, uint16_t x, uint16_t y, uint8_t buttons, uint8_t flags) {
    if (sock < 0) return;
    static uint32_t mouse_seq = 100;
    uint8_t pkt[sizeof(struct Q9MsgHeader) + sizeof(struct Q9MouseEventWire)];
    struct Q9MsgHeader hdr;
    struct Q9MouseEventWire ev;
    memcpy(hdr.magic, Q9_MAGIC, 4);
    hdr.version  = htons(Q9_PROTO_VERSION);
    hdr.type     = htons(Q9_MOUSE_EVENT);
    hdr.length   = htonl(sizeof(ev));
    hdr.sequence = htonl(mouse_seq++);
    ev.x       = htons(x);
    ev.y       = htons(y);
    ev.buttons = buttons;
    ev.flags   = flags;
    memcpy(pkt, &hdr, sizeof(hdr));
    memcpy(pkt + sizeof(hdr), &ev, sizeof(ev));
    (void)write(sock, pkt, sizeof(pkt));
}

static void send_key_event(int sock, uint8_t ch) {
    if (sock < 0) return;
    static uint32_t key_seq = 10000;
    uint8_t pkt[sizeof(struct Q9MsgHeader) + sizeof(struct Q9KeyEventWire)];
    struct Q9MsgHeader hdr;
    struct Q9KeyEventWire ev;
    memcpy(hdr.magic, Q9_MAGIC, 4);
    hdr.version  = htons(Q9_PROTO_VERSION);
    hdr.type     = htons(Q9_KEY_EVENT);
    hdr.length   = htonl(sizeof(ev));
    hdr.sequence = htonl(key_seq++);
    ev.ch       = ch;
    ev.flags    = 0;
    ev.reserved = 0;
    memcpy(pkt, &hdr, sizeof(hdr));
    memcpy(pkt + sizeof(hdr), &ev, sizeof(ev));
    (void)write(sock, pkt, sizeof(pkt));
}

// UDP-Scan + Verbindung + Handshake. Blockiert bis zu ~2s (UDP-Scan-Timeout).
// Bei indizierten Modi erwartet der Handshake zusaetzlich eine PALETTE-Nachricht
// zwischen VIDEO_INFO und FRAME_FULL.
static bool try_connect(int* sock_out, Q9VideoInfo* info_out, Q9Framebuffer* fb_out, Q9ClutEntry* clut_out,
                         char* host_out, size_t host_out_size, int* port_out) {
    struct Q9EmuInfo results[8];
    const char* env_host = getenv("Q9_FRAME_HOST");
    const char* env_port = getenv("Q9_FRAME_PORT");
    if (env_host && env_host[0] && env_port && env_port[0]) {
        strncpy(results[0].name, "Q9Flux", sizeof(results[0].name) - 1);
        results[0].name[sizeof(results[0].name) - 1] = 0;
        strncpy(results[0].host, env_host, sizeof(results[0].host) - 1);
        results[0].host[sizeof(results[0].host) - 1] = 0;
        results[0].port = atoi(env_port);
        printf("Direct connect override: %s:%d\n", results[0].host, results[0].port);
    } else {
        int n = udp_scan(results, 8);
        if (n <= 0) { printf("No emulator found.\n"); return false; }
        printf("Found emulator: %s (%s:%d)\n", results[0].name, results[0].host, results[0].port);
    }
    int sock = tcp_connect(results[0].host, results[0].port);
    if (sock < 0) { printf("Connection failed.\n"); return false; }
    if (send_hello(sock) != 0) { printf("HELLO failed.\n"); close(sock); return false; }

    struct Q9MsgHeader hdr;
    Q9VideoInfo info;
    if (recv_msg_header(sock, &hdr) != 0 || hdr.type != Q9_VIDEO_INFO || recv_video_info(sock, &info) != 0) {
        printf("VIDEO_INFO failed.\n");
        close(sock);
        return false;
    }

    if (q9_mode_is_indexed(info.mode)) {
        struct Q9MsgHeader phdr;
        if (recv_msg_header(sock, &phdr) != 0 || phdr.type != Q9_PALETTE || recv_palette(sock, clut_out) != 0) {
            printf("PALETTE failed.\n");
            close(sock);
            return false;
        }
    }

    Q9Framebuffer fb;
    fb.info = info;
    struct Q9MsgHeader hdr2;
    if (recv_msg_header(sock, &hdr2) != 0 || hdr2.type != Q9_FRAME_FULL || recv_frame_full(sock, &fb) != 0) {
        printf("FRAME_FULL failed.\n");
        close(sock);
        return false;
    }
    printf("Connected to %s:%d, Video: %dx%d, Mode %d\n", results[0].host, results[0].port, info.width, info.height, info.mode);
    *sock_out = sock;
    *info_out = info;
    *fb_out = fb;
    strncpy(host_out, results[0].host, host_out_size - 1);
    host_out[host_out_size - 1] = 0;
    *port_out = results[0].port;
    return true;
}

int main(int argc, char* argv[]) {
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init Error: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // Nearest-Neighbor fuer knackscharfe 1:1 Darstellung
    SDL_StartTextInput();

    SDL_Window* win = SDL_CreateWindow("Q9 Frame", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                        DEFAULT_W, DEFAULT_H + TOOLBAR_HEIGHT + STATUS_HEIGHT,
                                        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!win) { fprintf(stderr, "SDL_CreateWindow Error: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) { fprintf(stderr, "SDL_CreateRenderer Error: %s\n", SDL_GetError()); SDL_DestroyWindow(win); SDL_Quit(); return 1; }

    SDL_Rect buttons[BTN_COUNT];
    setup_buttons(buttons);

    // Optionales Startbild statt des gezeichneten Q9-Logos. Fehlt die Datei
    // oder schlaegt das Laden fehl, bleibt placeholder_tex einfach NULL und
    // render_frame() faellt automatisch auf draw_placeholder() zurueck.
    SDL_Texture* placeholder_tex = NULL;
    if (IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) {
        placeholder_tex = IMG_LoadTexture(ren, PLACEHOLDER_IMAGE_PATH);
        if (!placeholder_tex) {
            printf("No start image found (%s), using built-in title placeholder.\n", PLACEHOLDER_IMAGE_PATH);
        }
    }

    // Font bleibt fuer die gesamte Laufzeit offen: Hover-Tooltips + Button-Labels
    // werden einmalig vorgerendert, die Statuszeile aendert sich aber staendig
    // (Cursor-Position) und wird daher pro Frame neu gerendert.
    TTF_Font* font = NULL;
    TTF_Font* title_font = NULL;    // grosser Font fuer den "Q9 Frame"-Platzhalter-Titel
    TTF_Font* subtitle_font = NULL; // mittlerer Font fuer den Untertitel darunter
    SDL_Texture* label_tex[BTN_COUNT] = {NULL};
    int label_w[BTN_COUNT] = {0}, label_h[BTN_COUNT] = {0};
    if (TTF_Init() == 0) {
        font = TTF_OpenFont(TOOLTIP_FONT_PATH, 13);
        if (font) {
            for (int i = 0; i < BTN_COUNT; ++i) {
                SDL_Surface* surf = TTF_RenderText_Blended(font, BUTTON_LABELS[i], {255, 255, 255, 255});
                if (surf) {
                    label_tex[i] = SDL_CreateTextureFromSurface(ren, surf);
                    label_w[i] = surf->w;
                    label_h[i] = surf->h;
                    SDL_FreeSurface(surf);
                }
            }
        } else {
            fprintf(stderr, "TTF_OpenFont failed (%s): %s\n", TOOLTIP_FONT_PATH, TTF_GetError());
        }
        title_font = TTF_OpenFont(TITLE_FONT_PATH, 64);
        subtitle_font = TTF_OpenFont(TITLE_FONT_PATH, 22);
        if (!title_font) fprintf(stderr, "TTF_OpenFont failed (%s): %s\n", TITLE_FONT_PATH, TTF_GetError());
    }

    ConnState state = STATE_DISCONNECTED;
    int sock = -1;
    Q9VideoInfo info;
    Q9Framebuffer fb;
    fb.data = NULL;
    Q9ClutEntry clut[Q9_CLUT_ENTRIES];
    build_grayscale_clut(clut, 8); // sinnvoller Default/Fallback vor Empfang einer echten Palette
    SDL_Texture* tex = NULL;
    uint8_t* pixels = NULL;
    bool zoom2x = false;
    bool fullscreen = false;
    int video_w = DEFAULT_W, video_h = DEFAULT_H;
    char connected_host[128] = "";
    int connected_port = 0;

    auto apply_window_size = [&]() {
        if (fullscreen) return;
        int w = (video_w > 0 ? video_w : DEFAULT_W) * (zoom2x ? 2 : 1);
        int h = (video_h > 0 ? video_h : DEFAULT_H) * (zoom2x ? 2 : 1) + TOOLBAR_HEIGHT + STATUS_HEIGHT;
        SDL_Rect bounds;
        if (SDL_GetDisplayUsableBounds(0, &bounds) == 0) {
            if (w > bounds.w) w = bounds.w;
            if (h > bounds.h) h = bounds.h;
        }
        SDL_SetWindowSize(win, w, h);
    };

    auto get_video_area = [&]() -> SDL_Rect {
        int ww, wh;
        SDL_GetWindowSize(win, &ww, &wh);
        if (fullscreen) return {0, 0, ww, wh};
        return {0, TOOLBAR_HEIGHT, ww, wh - TOOLBAR_HEIGHT - STATUS_HEIGHT};
    };

    auto toggle_fullscreen = [&]() {
        fullscreen = !fullscreen;
        SDL_SetWindowFullscreen(win, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        if (!fullscreen) apply_window_size();
    };

    auto do_disconnect = [&]() {
        if (sock >= 0) { close(sock); sock = -1; }
        if (tex) { SDL_DestroyTexture(tex); tex = NULL; }
        if (pixels) { free(pixels); pixels = NULL; }
        if (fb.data) { free_framebuffer(&fb); }
        video_w = DEFAULT_W; video_h = DEFAULT_H;
        apply_window_size();
        state = STATE_DISCONNECTED;
    };

    bool server_available = false;
    struct timeval last_probe;
    gettimeofday(&last_probe, NULL);

    bool hw_csr_enabled = false;
    uint16_t hw_csr_x = 0, hw_csr_y = 0, hw_csr_mode = 0;
    uint16_t hw_csr_pat[16] = {0};

    auto render_frame = [&]() {
        int ww, wh;
        SDL_GetWindowSize(win, &ww, &wh);
        int mx, my;
        SDL_GetMouseState(&mx, &my);

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (!fullscreen) draw_toolbar(ren, ww, buttons, state, zoom2x, server_available);
        SDL_Rect video_area = get_video_area();
        bool in_video = (state == STATE_CONNECTED && hw_csr_enabled &&
                         mx >= video_area.x && mx < video_area.x + video_area.w &&
                         my >= video_area.y && my < video_area.y + video_area.h);
        SDL_ShowCursor(in_video ? SDL_DISABLE : SDL_ENABLE);
        if (state == STATE_CONNECTED && tex) {
            SDL_RenderCopy(ren, tex, NULL, &video_area);
            if (hw_csr_enabled && info.width > 0 && info.height > 0 && video_area.w > 0 && video_area.h > 0) {
                double sx = (double)video_area.w / (double)info.width;
                double sy = (double)video_area.h / (double)info.height;
                int pw = sx >= 1.0 ? (int)ceil(sx) : 1;
                int ph = sy >= 1.0 ? (int)ceil(sy) : 1;
                uint8_t cidx = (uint8_t)(hw_csr_mode & 0xFFu);
                bool csr_xor = (hw_csr_mode & 0x1000u) != 0;
                auto draw_csr_px = [&](int fx, int fy) {
                    if (fx < 0 || fy < 0 || fx >= (int)info.width || fy >= (int)info.height) return;
                    uint8_t out_idx = cidx;
                    if (csr_xor && fb.data) {
                        out_idx = fb.data[(size_t)fy * info.width + (size_t)fx] ^ cidx;
                    }
                    SDL_SetRenderDrawColor(ren, clut[out_idx].r, clut[out_idx].g, clut[out_idx].b, 255);
                    SDL_Rect px = {video_area.x + (int)((double)fx * sx),
                                   video_area.y + (int)((double)fy * sy),
                                   pw, ph};
                    SDL_RenderFillRect(ren, &px);
                };
                if (hw_csr_mode & 0x4000u) {
                    /* Crosshair cursor */
                    SDL_SetRenderDrawColor(ren, clut[cidx].r, clut[cidx].g, clut[cidx].b, 255);
                    SDL_Rect hline = {video_area.x, video_area.y + (int)((double)hw_csr_y * sy), video_area.w, ph};
                    SDL_Rect vline = {video_area.x + (int)((double)hw_csr_x * sx), video_area.y, pw, video_area.h};
                    SDL_RenderFillRect(ren, &hline);
                    SDL_RenderFillRect(ren, &vline);
                } else {
                    int dim = (hw_csr_mode & 0x8000u) ? 16 : 8;
                    for (int cy = 0; cy < dim; ++cy) {
                        uint16_t bits = hw_csr_pat[cy];
                        for (int cx = 0; cx < dim; ++cx) {
                            if (bits & (uint16_t)(0x8000u >> cx)) {
                                draw_csr_px((int)hw_csr_x + cx, (int)hw_csr_y + cy);
                            }
                        }
                    }
                }
            }
        } else if (state == STATE_CONNECTING) {
            SDL_SetRenderDrawColor(ren, 220, 180, 40, 255);
            SDL_RenderFillRect(ren, &video_area);
            const char* msg = "Connecting...";
            int tw = 0, th = 0;
            if (font) TTF_SizeText(font, msg, &tw, &th);
            render_text(ren, font, msg, video_area.x + video_area.w/2 - tw/2, video_area.y + video_area.h/2 - th/2, {20, 20, 20, 255});
        } else if (placeholder_tex) {
            SDL_RenderCopy(ren, placeholder_tex, NULL, &video_area);
        } else if (title_font) {
            draw_title_placeholder(ren, video_area, title_font, subtitle_font);
        } else {
            draw_placeholder(ren, video_area);
        }

        // Statuszeile + Tooltips nur im Fenstermodus
        if (!fullscreen) {
        SDL_Rect status_bar = {0, wh - STATUS_HEIGHT, ww, STATUS_HEIGHT};
        SDL_SetRenderDrawColor(ren, 70, 160, 70, 255);
        SDL_RenderFillRect(ren, &status_bar);
        char status_text[192];
        if (state == STATE_CONNECTED) {
            int scale = zoom2x ? 2 : 1;
            int cx = -1, cy = -1;
            if (mx >= video_area.x && mx < video_area.x + video_area.w &&
                my >= video_area.y && my < video_area.y + video_area.h) {
                cx = (mx - video_area.x) / scale;
                cy = (my - video_area.y) / scale;
            }
            if (cx >= 0)
                snprintf(status_text, sizeof(status_text), "Connected: %s:%d   %s  %dx%d   Cursor: %d,%d",
                         connected_host, connected_port, mode_name(info.mode), info.width, info.height, cx, cy);
            else
                snprintf(status_text, sizeof(status_text), "Connected: %s:%d   %s  %dx%d",
                         connected_host, connected_port, mode_name(info.mode), info.width, info.height);
        } else if (state == STATE_CONNECTING) {
            snprintf(status_text, sizeof(status_text), "Connecting...");
        } else if (state == STATE_ERROR) {
            snprintf(status_text, sizeof(status_text), "Connection failed");
        } else {
            snprintf(status_text, sizeof(status_text), "Not connected");
        }
        render_text(ren, font, status_text, status_bar.x + 6, status_bar.y + 3, {20, 20, 20, 255});

        SDL_Point mouse = {mx, my};
        for (int i = 0; i < BTN_COUNT; ++i) {
            if (label_tex[i] && SDL_PointInRect(&mouse, &buttons[i])) {
                int tip_w = label_w[i] + 8, tip_h = label_h[i] + 4;
                int offset = 10;
                int tip_x = mx + offset, tip_y = my - offset - tip_h;
                if (tip_y < 0) tip_y = 0;
                if (tip_x + tip_w > ww) tip_x = ww - tip_w;
                SDL_Rect tip_bg = {tip_x, tip_y, tip_w, tip_h};
                SDL_SetRenderDrawColor(ren, 0, 0, 0, 230);
                SDL_RenderFillRect(ren, &tip_bg);
                SDL_SetRenderDrawColor(ren, 230, 200, 0, 255);
                SDL_RenderDrawRect(ren, &tip_bg);
                SDL_Rect tip_text = {tip_bg.x + 4, tip_bg.y + 2, label_w[i], label_h[i]};
                SDL_RenderCopy(ren, label_tex[i], NULL, &tip_text);
                break;
            }
        }
        } // !fullscreen

        SDL_RenderPresent(ren);
    };

    bool running = true;
    uint8_t mouse_buttons = 0;
    int last_sent_mx = -1, last_sent_my = -1;
    SDL_Event e;
    while (running) {
        if (state != STATE_CONNECTED) {
            struct timeval now;
            gettimeofday(&now, NULL);
            double elapsed_ms = (now.tv_sec - last_probe.tv_sec) * 1000.0 + (now.tv_usec - last_probe.tv_usec) / 1000.0;
            if (elapsed_ms >= 2000.0) {
                last_probe = now;
                struct Q9EmuInfo probe[1];
                server_available = udp_scan(probe, 1, 250) > 0; // kurzer Ping statt vollem 2s-Scan
            }
        }
        if (state == STATE_CONNECTED) {
            for (int pkt_i = 0; pkt_i < 16 && state == STATE_CONNECTED; ++pkt_i) {
                fd_set fds;
                FD_ZERO(&fds);
                FD_SET(sock, &fds);
                struct timeval tv = {0, pkt_i == 0 ? 10000 : 0}; // 10ms first, then non-blocking drain
                int sel = select(sock+1, &fds, 0, 0, &tv);
                if (!(sel > 0 && FD_ISSET(sock, &fds))) break;
                struct Q9MsgHeader uhdr;
                if (recv_msg_header(sock, &uhdr) == 0 && uhdr.type == Q9_FRAME_UPDATE) {
                    Q9DirtyRectHeader rect;
                    size_t got = 0;
                    while (got < sizeof(rect)) {
                        ssize_t rn = read(sock, (uint8_t*)&rect + got, sizeof(rect) - got);
                        if (rn <= 0) break;
                        got += rn;
                    }
                    dirtyrect_ntoh(&rect);
                    size_t rect_stride = stride_for_bpp(rect.w, info.bpp);
                    size_t rect_size = rect_stride * rect.h;
                    uint8_t* rbuf = (uint8_t*)malloc(rect_size);
                    got = 0;
                    while (got < rect_size) {
                        ssize_t rn = read(sock, rbuf + got, rect_size - got);
                        if (rn <= 0) break;
                        got += rn;
                    }
                    size_t x_byte_offset = ((size_t)rect.x * info.bpp) / 8;
                    for (int r = 0; r < rect.h; ++r) {
                        memcpy(fb.data + (rect.y + r) * info.stride + x_byte_offset,
                               rbuf + r * rect_stride, rect_stride);
                    }
                    free(rbuf);
                    uint8_t* rect_pixels = (uint8_t*)malloc((size_t)rect.w * rect.h * 4);
                    convert_rect(fb, clut, rect.x, rect.y, rect.w, rect.h, rect_pixels);
                    SDL_Rect sdl_rect = {rect.x, rect.y, rect.w, rect.h};
                    SDL_UpdateTexture(tex, &sdl_rect, rect_pixels, rect.w * 4);
                    free(rect_pixels);
                } else if (uhdr.type == Q9_CURSOR_SHAPE) {
                    Q9CursorShapeWire wire;
                    size_t got = 0;
                    while (got < sizeof(wire)) {
                        ssize_t rn = read(sock, (uint8_t*)&wire + got, sizeof(wire) - got);
                        if (rn <= 0) break;
                        got += rn;
                    }
                    if (got == sizeof(wire)) {
                        hw_csr_mode = ntohs(wire.mode);
                        for (int ci = 0; ci < 16; ++ci) hw_csr_pat[ci] = ntohs(wire.pattern[ci]);
                    }
                } else if (uhdr.type == Q9_CURSOR_POS) {
                    Q9CursorPosWire wire;
                    size_t got = 0;
                    while (got < sizeof(wire)) {
                        ssize_t rn = read(sock, (uint8_t*)&wire + got, sizeof(wire) - got);
                        if (rn <= 0) break;
                        got += rn;
                    }
                    if (got == sizeof(wire)) {
                        hw_csr_x       = ntohs(wire.x);
                        hw_csr_y       = ntohs(wire.y);
                        hw_csr_enabled = (wire.enabled != 0);
                    }
                } else if (uhdr.type == Q9_VIDEO_INFO) {
                    // Live-Moduswechsel: Server sendet neues VIDEO_INFO (+PALETTE)
                    // + FRAME_FULL mitten in der Verbindung, statt die Verbindung
                    // zu trennen. Komplett rekonfigurieren statt abzubrechen.
                    printf("Video format change detected, reconfiguring...\n");
                    Q9VideoInfo new_info;
                    bool ok = recv_video_info(sock, &new_info) == 0;
                    Q9ClutEntry new_clut[Q9_CLUT_ENTRIES];
                    if (ok && q9_mode_is_indexed(new_info.mode)) {
                        struct Q9MsgHeader phdr;
                        ok = recv_msg_header(sock, &phdr) == 0 && phdr.type == Q9_PALETTE
                             && recv_palette(sock, new_clut) == 0;
                    }
                    Q9Framebuffer new_fb;
                    new_fb.data = NULL;
                    if (ok) {
                        new_fb.info = new_info;
                        struct Q9MsgHeader fhdr2;
                        ok = recv_msg_header(sock, &fhdr2) == 0 && fhdr2.type == Q9_FRAME_FULL
                             && recv_frame_full(sock, &new_fb) == 0;
                    }
                    if (!ok) {
                        printf("Reconfiguration failed.\n");
                        if (new_fb.data) free_framebuffer(&new_fb);
                        do_disconnect();
                        state = STATE_ERROR;
                    } else {
                        free_framebuffer(&fb);
                        fb = new_fb;
                        info = new_info;
                        if (q9_mode_is_indexed(info.mode)) memcpy(clut, new_clut, sizeof(clut));
                        video_w = info.width; video_h = info.height;
                        apply_window_size();
                        SDL_DestroyTexture(tex);
                        free(pixels);
                        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, info.width, info.height);
                        pixels = (uint8_t*)malloc((size_t)info.width * info.height * 4);
                        convert_framebuffer(fb, clut, pixels);
                        SDL_UpdateTexture(tex, NULL, pixels, info.width * 4);
                        printf("Reconfigured: %dx%d, Mode %d\n", info.width, info.height, info.mode);
                    }
                } else {
                    printf("Connection lost or protocol error.\n");
                    do_disconnect();
                    state = STATE_ERROR;
                }
            }
        } else {
            SDL_Delay(16);
        }

        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                running = false;
            } else if (e.type == SDL_KEYDOWN &&
                       (e.key.keysym.sym == SDLK_F11 ||
                        ((e.key.keysym.mod & KMOD_GUI) && e.key.keysym.sym == SDLK_f))) {
                toggle_fullscreen();
            } else if (e.type == SDL_TEXTINPUT && state == STATE_CONNECTED && sock >= 0) {
                for (const char* p = e.text.text; *p; ++p) {
                    unsigned char c = (unsigned char)*p;
                    if (c >= 0x20 && c <= 0x7E) {
                        send_key_event(sock, c);
                    }
                }
            } else if (e.type == SDL_KEYDOWN && state == STATE_CONNECTED && sock >= 0) {
                SDL_Keycode sym = e.key.keysym.sym;
                SDL_Keymod  mod = (SDL_Keymod)e.key.keysym.mod;
                uint8_t ch = 0;
                if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) ch = 0x0D;
                else if (sym == SDLK_BACKSPACE) ch = 0x08;
                else if (sym == SDLK_TAB)       ch = 0x09;
                else if (sym == SDLK_ESCAPE)    ch = 0x1B;
                else if (sym == SDLK_UP)        ch = 0x10;
                else if (sym == SDLK_DOWN)      ch = 0x0E;
                else if (sym == SDLK_RIGHT)     ch = 0x06;
                else if (sym == SDLK_LEFT)      ch = 0x02;
                else if (sym == SDLK_HOME)      ch = 0x01;
                else if (sym == SDLK_END)       ch = 0x05;
                else if (sym == SDLK_DELETE)    ch = 0x04;
                else if (sym == SDLK_PAGEUP)    ch = 0x1A;
                else if (sym == SDLK_PAGEDOWN)  ch = 0x16;
                else if ((mod & KMOD_CTRL) && sym >= SDLK_a && sym <= SDLK_z) {
                    ch = (uint8_t)(sym - SDLK_a + 1);
                }
                if (ch != 0) {
                    send_key_event(sock, ch);
                }
            } else if (e.type == SDL_MOUSEMOTION && state == STATE_CONNECTED && sock >= 0) {
                SDL_Rect va = get_video_area();
                if (va.w > 0 && va.h > 0 &&
                    e.motion.x >= va.x && e.motion.x < va.x + va.w &&
                    e.motion.y >= va.y && e.motion.y < va.y + va.h) {
                    int vx = (int)((int64_t)(e.motion.x - va.x) * info.width / va.w);
                    int vy = (int)((int64_t)(e.motion.y - va.y) * info.height / va.h);
                    if (vy <= 3) vy = 0; // Snap top 4px edge to Y=0 for VCS toolbox menu bar
                    if (vx != last_sent_mx || vy != last_sent_my) {
                        last_sent_mx = vx;
                        last_sent_my = vy;
                        send_mouse_event(sock, (uint16_t)vx, (uint16_t)vy, mouse_buttons, 0);
                    }
                }
            } else if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
                       state == STATE_CONNECTED && sock >= 0 &&
                       (fullscreen || e.button.y >= TOOLBAR_HEIGHT)) {
                SDL_Rect va = get_video_area();
                int vx = (va.w > 0) ? (int)((int64_t)(e.button.x - va.x) * info.width / va.w) : 0;
                int vy = (va.h > 0) ? (int)((int64_t)(e.button.y - va.y) * info.height / va.h) : 0;
                if (vy >= 0 && vy <= 3) vy = 0; // Snap top 4px edge to Y=0 for VCS toolbox menu bar
                uint8_t bit = 0;
                if (e.button.button == SDL_BUTTON_LEFT) bit = 1;
                else if (e.button.button == SDL_BUTTON_MIDDLE) bit = 2;
                else if (e.button.button == SDL_BUTTON_RIGHT) bit = 4;
                if (bit != 0) {
                    if (e.type == SDL_MOUSEBUTTONDOWN) mouse_buttons |= bit;
                    else mouse_buttons &= (uint8_t)~bit;
                    if (vx < 0) vx = 0;
                    if (vy < 0) vy = 0;
                    if (vx >= info.width) vx = info.width - 1;
                    if (vy >= info.height) vy = info.height - 1;
                    last_sent_mx = vx;
                    last_sent_my = vy;
                    send_mouse_event(sock, (uint16_t)vx, (uint16_t)vy, mouse_buttons, 0);
                }
            } else if (e.type == SDL_MOUSEBUTTONUP && state == STATE_CONNECTED && sock >= 0) {
                uint8_t bit = 0;
                if (e.button.button == SDL_BUTTON_LEFT) bit = 1;
                else if (e.button.button == SDL_BUTTON_MIDDLE) bit = 2;
                else if (e.button.button == SDL_BUTTON_RIGHT) bit = 4;
                if (bit != 0 && (mouse_buttons & bit)) {
                    mouse_buttons &= (uint8_t)~bit;
                    uint16_t sx = (uint16_t)(last_sent_mx >= 0 ? last_sent_mx : 0);
                    uint16_t sy = (uint16_t)(last_sent_my >= 0 ? last_sent_my : 0);
                    send_mouse_event(sock, sx, sy, mouse_buttons, 0);
                }
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                SDL_Point p = {e.button.x, e.button.y};
                if (SDL_PointInRect(&p, &buttons[BTN_CONNECT]) && state != STATE_CONNECTED && state != STATE_CONNECTING) {
                    state = STATE_CONNECTING; // sofortiges optisches Feedback, noch vor dem blockierenden Scan
                    render_frame();
                    Q9VideoInfo new_info;
                    Q9Framebuffer new_fb;
                    Q9ClutEntry new_clut[Q9_CLUT_ENTRIES];
                    memset(new_clut, 0, sizeof(new_clut));
                    int new_sock;
                    char new_host[128];
                    int new_port;
                    if (try_connect(&new_sock, &new_info, &new_fb, new_clut, new_host, sizeof(new_host), &new_port)) {
                        sock = new_sock; info = new_info; fb = new_fb;
                        memcpy(clut, new_clut, sizeof(clut));
                        strncpy(connected_host, new_host, sizeof(connected_host) - 1);
                        connected_port = new_port;
                        video_w = info.width; video_h = info.height;
                        apply_window_size();
                        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, info.width, info.height);
                        pixels = (uint8_t*)malloc((size_t)info.width * info.height * 4);
                        convert_framebuffer(fb, clut, pixels);
                        SDL_UpdateTexture(tex, NULL, pixels, info.width * 4);
                        state = STATE_CONNECTED;
                    } else {
                        state = STATE_ERROR;
                    }
                } else if (SDL_PointInRect(&p, &buttons[BTN_DISCONNECT]) && state == STATE_CONNECTED) {
                    do_disconnect();
                } else if (SDL_PointInRect(&p, &buttons[BTN_ZOOM])) {
                    zoom2x = !zoom2x;
                    apply_window_size();
                } else if (SDL_PointInRect(&p, &buttons[BTN_SHOT])) {
                    int ww, wh;
                    SDL_GetWindowSize(win, &ww, &wh);
                    take_screenshot(ren, ww, wh);
                } else if (SDL_PointInRect(&p, &buttons[BTN_FULLSCREEN])) {
                    toggle_fullscreen();
                }
            }
        }

        render_frame();
    }

    do_disconnect();
    for (int i = 0; i < BTN_COUNT; ++i) {
        if (label_tex[i]) SDL_DestroyTexture(label_tex[i]);
    }
    if (placeholder_tex) SDL_DestroyTexture(placeholder_tex);
    if (font) TTF_CloseFont(font);
    if (title_font) TTF_CloseFont(title_font);
    if (subtitle_font) TTF_CloseFont(subtitle_font);
    TTF_Quit();
    IMG_Quit();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
