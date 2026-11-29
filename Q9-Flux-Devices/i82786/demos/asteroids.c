/*
 * File:        asteroids.c
 *
 * Description: Classic Phosphor-Green Vector CRT Asteroids for OS-9/68k
 *              VCS OS-9 Windows V3.3 (Intel A82786 Graphics Coprocessor).
 *              Uses 8 custom phosphor-green CLUT entries (200..207) so
 *              desktop palette colors remain untouched, and hardware GP
 *              vector lines (_ss_mvabs / _ss_line) with fixed-point trig.
 * Owner:       afoe / ida
 * Version:     0.10
 *
 * Controls:
 *   A / J / Left   : Rotate left
 *   D / L / Right  : Rotate right
 *   W / I / Up     : Thrust
 *   Space / F / CR : Fire laser
 *   H / S / Down   : Hyperspace
 *   P              : Pause
 *   R              : Restart (on Game Over)
 *   Q / ESC        : Quit
 */

#include <stdio.h>
#include <errno.h>
#include <sgstat.h>

#include "/dd/GDP/DEFS/w.h"
#include "/dd/GDP/DEFS/gdpmodes.h"

#define WIN_W        640
#define WIN_H        480
#define HUD_H         24
#define PLAY_TOP      28
#define PLAY_BOT     (WIN_H - 6)
#define PLAY_LEFT      6
#define PLAY_RIGHT   (WIN_W - 6)

/* Custom phosphor-green CLUT indices (unused by VCS desktop UI) */
#define C_BG         200   /* Deep CRT phosphor black-green */
#define C_GRID       201   /* Faint CRT glow / distant stars */
#define C_DIM        202   /* Dim phosphor green */
#define C_MED_DARK   203   /* Medium-dark phosphor green */
#define C_MED        204   /* Classic arcade green (large asteroids, HUD) */
#define C_BRIGHT     205   /* Bright phosphor green (medium asteroids, ship) */
#define C_GLOW       206   /* High-intensity beam (small asteroids, shots) */
#define C_HOT        207   /* Overdriven white-green CRT hotspot */

#define MAX_AST       28
#define MAX_BULLETS    8
#define MAX_SPARKS    48
#define MAX_STARS     36

#define FP_SHIFT       8
#define FP_ONE       256

/* 64-step sine table scaled by 256 (0..63 = 0..360 deg) */
static short sin64[64] = {
       0,   25,   50,   74,   98,  121,  142,  162,
     181,  198,  213,  226,  237,  245,  251,  255,
     256,  255,  251,  245,  237,  226,  213,  198,
     181,  162,  142,  121,   98,   74,   50,   25,
       0,  -25,  -50,  -74,  -98, -121, -142, -162,
    -181, -198, -213, -226, -237, -245, -251, -255,
    -256, -255, -251, -245, -237, -226, -213, -198,
    -181, -162, -142, -121,  -98,  -74,  -50,  -25
};

/* 4 jagged asteroid vector shapes (8 vertices, radius ~100) */
static short ast_shapes[4][8][2] = {
    { { 95,  15}, { 62,  78}, {-12,  92}, {-78,  65},
      {-98, -10}, {-60, -76}, { 18, -94}, { 76, -55} },
    { { 88,  30}, { 40,  95}, {-35,  82}, {-92,  35},
      {-70, -45}, {-22, -96}, { 50, -80}, { 96, -25} },
    { { 98,   0}, { 55,  60}, {  5,  96}, {-68,  72},
      {-94,   8}, {-52, -88}, { 28, -70}, { 72, -62} },
    { { 80,  48}, { 18,  90}, {-55,  78}, {-96,  12},
      {-76, -65}, { -5, -92}, { 64, -74}, { 94, -18} }
};

typedef struct {
    int  active;
    long x, y;          /* fixed-point << 8 */
    long vx, vy;
    int  angle;         /* 0..63 */
    int  rot_vel;       /* -1..1 */
    int  size;          /* 3=large, 2=medium, 1=small */
    int  radius;        /* pixels */
    int  shape;         /* 0..3 */
    int  drawn;
    int  old_x[8], old_y[8];
} Asteroid;

typedef struct {
    int  active;
    long x, y;
    long vx, vy;
    int  life;
    int  drawn;
    int  ox1, oy1, ox2, oy2;
} Bullet;

typedef struct {
    int  active;
    long x, y;
    long vx, vy;
    int  life;
    int  max_life;
    int  drawn;
    int  ox, oy;
} Spark;

typedef struct {
    int x, y;
    int col;
} Star;

typedef struct {
    int  alive;
    long x, y;
    long vx, vy;
    int  angle;         /* 0..63 */
    int  thrust;
    int  invuln;
    int  respawn;
    int  drawn;
    int  ox[5], oy[5];  /* 4 ship vertices + flame tip */
    int  had_flame;
} Ship;

static unsigned long rng_state = 0x13572468L;
static Asteroid asts[MAX_AST];
static Bullet   bullets[MAX_BULLETS];
static Spark    sparks[MAX_SPARKS];
static Star     stars[MAX_STARS];
static Ship     ship;

static int  g_fd = -1;
static int  g_score = 0;
static int  g_hiscore = 0;
static int  g_lives = 3;
static int  g_wave = 1;
static int  g_paused = 0;
static int  g_gameover = 0;
static int  g_frame = 0;
static int  g_hud_dirty = 1;

static int iabs(x)
int x;
{
    return (x < 0) ? -x : x;
}

static int isin(a)
int a;
{
    return (int)sin64[a & 63];
}

static int icos(a)
int a;
{
    return (int)sin64[(a + 16) & 63];
}

static unsigned int rnd()
{
    rng_state = rng_state * 1103515245L + 12345L;
    return (unsigned int)((rng_state >> 16) & 0x7FFF);
}

static int clamp_x(x)
int x;
{
    if (x < PLAY_LEFT)  return PLAY_LEFT;
    if (x > PLAY_RIGHT) return PLAY_RIGHT;
    return x;
}

static int clamp_y(y)
int y;
{
    if (y < PLAY_TOP) return PLAY_TOP;
    if (y > PLAY_BOT) return PLAY_BOT;
    return y;
}

static void draw_seg(x1, y1, x2, y2)
int x1, y1, x2, y2;
{
    x1 = clamp_x(x1); y1 = clamp_y(y1);
    x2 = clamp_x(x2); y2 = clamp_y(y2);
    _ss_mvabs(g_fd, x1, y1);
    _ss_line(g_fd, x2 - x1, y2 - y1);
}

static void setup_palette(fd)
int fd;
{
    _ss_clut(fd, C_BG,       0x00041004L);
    _ss_clut(fd, C_GRID,     0x00082C0CL);
    _ss_clut(fd, C_DIM,      0x00105018L);
    _ss_clut(fd, C_MED_DARK, 0x00187C24L);
    _ss_clut(fd, C_MED,      0x0024B034L);
    _ss_clut(fd, C_BRIGHT,   0x0040E454L);
    _ss_clut(fd, C_GLOW,     0x0078FF84L);
    _ss_clut(fd, C_HOT,      0x00D0FFD8L);
}

static void draw_frame_border()
{
    int i;
    _ss_color(g_fd, C_MED_DARK, C_BG);
    _ss_mvabs(g_fd, 2, 2);
    _ss_line(g_fd, WIN_W - 5, 0);
    _ss_line(g_fd, 0, WIN_H - 5);
    _ss_line(g_fd, -(WIN_W - 5), 0);
    _ss_line(g_fd, 0, -(WIN_H - 5));

    _ss_color(g_fd, C_DIM, C_BG);
    _ss_mvabs(g_fd, 4, HUD_H);
    _ss_line(g_fd, WIN_W - 9, 0);

    _ss_color(g_fd, C_GRID, C_BG);
    for (i = 64; i < WIN_W - 16; i += 64) {
        _ss_mvabs(g_fd, i, PLAY_TOP);
        _ss_line(g_fd, 0, 4);
        _ss_mvabs(g_fd, i, PLAY_BOT - 4);
        _ss_line(g_fd, 0, 4);
    }
}

static void init_stars()
{
    int i;
    for (i = 0; i < MAX_STARS; i++) {
        stars[i].x = PLAY_LEFT + 8 + (int)(rnd() % (PLAY_RIGHT - PLAY_LEFT - 16));
        stars[i].y = PLAY_TOP  + 8 + (int)(rnd() % (PLAY_BOT  - PLAY_TOP  - 16));
        stars[i].col = (i & 3) == 0 ? C_DIM : C_GRID;
    }
}

static void draw_stars()
{
    int i, c;
    for (i = 0; i < MAX_STARS; i++) {
        c = stars[i].col;
        if (((g_frame + i * 7) & 31) == 0)
            c = C_MED_DARK;
        _ss_color(g_fd, c, C_BG);
        _ss_mvabs(g_fd, stars[i].x, stars[i].y);
        _ss_line(g_fd, 1, 0);
    }
}

static void spawn_sparks(x, y, count, speed)
long x, y;
int count, speed;
{
    int i, n, ang, spd;
    n = 0;
    for (i = 0; i < MAX_SPARKS && n < count; i++) {
        if (!sparks[i].active) {
            ang = (int)(rnd() & 63);
            spd = speed / 2 + (int)(rnd() % (speed + 1));
            sparks[i].active   = 1;
            sparks[i].drawn    = 0;
            sparks[i].x        = x;
            sparks[i].y        = y;
            sparks[i].vx       = ((long)icos(ang) * spd) >> 4;
            sparks[i].vy       = ((long)isin(ang) * spd) >> 4;
            sparks[i].max_life = 14 + (int)(rnd() % 14);
            sparks[i].life     = sparks[i].max_life;
            n++;
        }
    }
}

static void spawn_asteroid(x, y, size)
long x, y;
int size;
{
    int i, ang, spd;
    for (i = 0; i < MAX_AST; i++) {
        if (!asts[i].active) {
            ang = (int)(rnd() & 63);
            spd = (4 - size) * 14 + (int)(rnd() % 18);
            asts[i].active  = 1;
            asts[i].drawn   = 0;
            asts[i].x       = x;
            asts[i].y       = y;
            asts[i].vx      = ((long)icos(ang) * spd) >> 4;
            asts[i].vy      = ((long)isin(ang) * spd) >> 4;
            asts[i].angle   = (int)(rnd() & 63);
            asts[i].rot_vel = (rnd() & 1) ? 1 : -1;
            asts[i].size    = size;
            asts[i].radius  = (size == 3) ? 34 : ((size == 2) ? 20 : 11);
            asts[i].shape   = (int)(rnd() & 3);
            return;
        }
    }
}

static void spawn_wave(wave)
int wave;
{
    int i, count, px, py;
    count = 3 + wave;
    if (count > 10) count = 10;
    for (i = 0; i < count; i++) {
        do {
            px = PLAY_LEFT + 40 + (int)(rnd() % (PLAY_RIGHT - PLAY_LEFT - 80));
            py = PLAY_TOP  + 40 + (int)(rnd() % (PLAY_BOT  - PLAY_TOP  - 80));
        } while (iabs(px - WIN_W / 2) < 95 && iabs(py - WIN_H / 2) < 95);
        spawn_asteroid((long)px << FP_SHIFT, (long)py << FP_SHIFT, 3);
    }
}

static void reset_ship()
{
    ship.alive     = 1;
    ship.x         = ((long)(WIN_W / 2)) << FP_SHIFT;
    ship.y         = ((long)((PLAY_TOP + PLAY_BOT) / 2)) << FP_SHIFT;
    ship.vx        = 0;
    ship.vy        = 0;
    ship.angle     = 48; /* pointing up */
    ship.thrust    = 0;
    ship.invuln    = 75;
    ship.respawn   = 0;
    ship.drawn     = 0;
    ship.had_flame = 0;
}

static void reset_game()
{
    int i;
    for (i = 0; i < MAX_AST; i++)     { asts[i].active = 0; asts[i].drawn = 0; }
    for (i = 0; i < MAX_BULLETS; i++) { bullets[i].active = 0; bullets[i].drawn = 0; }
    for (i = 0; i < MAX_SPARKS; i++)  { sparks[i].active = 0; sparks[i].drawn = 0; }

    _ss_color(g_fd, C_BG, C_BG);
    _ss_mvabs(g_fd, 0, 0);
    _ss_fill(g_fd, WIN_W - 1, WIN_H - 1);

    g_score    = 0;
    g_lives    = 3;
    g_wave     = 1;
    g_paused   = 0;
    g_gameover = 0;
    g_hud_dirty = 1;

    draw_frame_border();
    init_stars();
    draw_stars();
    reset_ship();
    spawn_wave(g_wave);
}

static void draw_mini_ship(cx, cy, col)
int cx, cy, col;
{
    _ss_color(g_fd, col, C_BG);
    _ss_mvabs(g_fd, cx, cy - 6);
    _ss_line(g_fd, 5, 11);
    _ss_line(g_fd, -5, -3);
    _ss_line(g_fd, -5, 3);
    _ss_line(g_fd, 5, -11);
}

static void draw_hud()
{
    char buf[80];
    int i;
    if (!g_hud_dirty) return;
    g_hud_dirty = 0;

    _ss_color(g_fd, C_BG, C_BG);
    _ss_mvabs(g_fd, 4, 4);
    _ss_fill(g_fd, WIN_W - 10, HUD_H - 6);

    sprintf(buf, "SCORE %05d  HI %05d  W%02d", g_score, g_hiscore, g_wave);
    _ss_color(g_fd, C_BRIGHT, C_BG);
    _ss_tmov(g_fd, 10, 7);
    write(g_fd, buf, strlen(buf));

    _ss_color(g_fd, C_MED_DARK, C_BG);
    _ss_tmov(g_fd, 290, 7);
    write(g_fd, "A/D:ROT W:THR SPC:FIRE Q:QUIT", 29);

    for (i = 0; i < g_lives && i < 6; i++) {
        draw_mini_ship(WIN_W - 18 - i * 16, 13, C_GLOW);
    }
}

static void erase_ship()
{
    if (!ship.drawn) return;
    _ss_color(g_fd, C_BG, C_BG);
    draw_seg(ship.ox[0], ship.oy[0], ship.ox[1], ship.oy[1]);
    draw_seg(ship.ox[1], ship.oy[1], ship.ox[2], ship.oy[2]);
    draw_seg(ship.ox[2], ship.oy[2], ship.ox[3], ship.oy[3]);
    draw_seg(ship.ox[3], ship.oy[3], ship.ox[0], ship.oy[0]);
    if (ship.had_flame) {
        draw_seg(ship.ox[1], ship.oy[1], ship.ox[4], ship.oy[4]);
        draw_seg(ship.ox[3], ship.oy[3], ship.ox[4], ship.oy[4]);
    }
    ship.drawn = 0;
    ship.had_flame = 0;
}

static void draw_ship()
{
    int cx, cy, ca, sa, col, fl;
    int nx[5], ny[5];

    if (!ship.alive) return;
    if (ship.invuln > 0 && (g_frame & 2)) return;

    cx = (int)(ship.x >> FP_SHIFT);
    cy = (int)(ship.y >> FP_SHIFT);
    ca = icos(ship.angle);
    sa = isin(ship.angle);

    nx[0] = cx + ((13 * ca) >> 8);
    ny[0] = cy + ((13 * sa) >> 8);
    nx[1] = cx + ((-9 * ca - 8 * sa) >> 8);
    ny[1] = cy + ((-9 * sa + 8 * ca) >> 8);
    nx[2] = cx + ((-4 * ca) >> 8);
    ny[2] = cy + ((-4 * sa) >> 8);
    nx[3] = cx + ((-9 * ca + 8 * sa) >> 8);
    ny[3] = cy + ((-9 * sa - 8 * ca) >> 8);

    col = (ship.invuln > 0) ? C_MED : C_HOT;
    _ss_color(g_fd, col, C_BG);
    draw_seg(nx[0], ny[0], nx[1], ny[1]);
    draw_seg(nx[1], ny[1], nx[2], ny[2]);
    draw_seg(nx[2], ny[2], nx[3], ny[3]);
    draw_seg(nx[3], ny[3], nx[0], ny[0]);

    ship.had_flame = 0;
    if (ship.thrust && (g_frame & 1)) {
        fl = 14 + (int)(rnd() & 7);
        nx[4] = cx + ((-fl * ca) >> 8);
        ny[4] = cy + ((-fl * sa) >> 8);
        _ss_color(g_fd, C_GLOW, C_BG);
        draw_seg(nx[1], ny[1], nx[4], ny[4]);
        draw_seg(nx[3], ny[3], nx[4], ny[4]);
        ship.ox[4] = nx[4];
        ship.oy[4] = ny[4];
        ship.had_flame = 1;
    }

    ship.ox[0] = nx[0]; ship.oy[0] = ny[0];
    ship.ox[1] = nx[1]; ship.oy[1] = ny[1];
    ship.ox[2] = nx[2]; ship.oy[2] = ny[2];
    ship.ox[3] = nx[3]; ship.oy[3] = ny[3];
    ship.drawn = 1;
}

static void erase_asteroid(a)
Asteroid *a;
{
    int i, j;
    if (!a->drawn) return;
    _ss_color(g_fd, C_BG, C_BG);
    for (i = 0; i < 8; i++) {
        j = (i + 1) & 7;
        draw_seg(a->old_x[i], a->old_y[i], a->old_x[j], a->old_y[j]);
    }
    a->drawn = 0;
}

static void draw_asteroid(a)
Asteroid *a;
{
    int i, j, cx, cy, ca, sa, r, col;
    long vx, vy;
    if (!a->active) return;
    cx = (int)(a->x >> FP_SHIFT);
    cy = (int)(a->y >> FP_SHIFT);
    ca = icos(a->angle);
    sa = isin(a->angle);
    r  = a->radius;

    for (i = 0; i < 8; i++) {
        vx = (long)ast_shapes[a->shape][i][0] * r;
        vy = (long)ast_shapes[a->shape][i][1] * r;
        a->old_x[i] = cx + (int)((vx * ca - vy * sa) >> 15);
        a->old_y[i] = cy + (int)((vx * sa + vy * ca) >> 15);
    }

    col = (a->size == 3) ? C_MED : ((a->size == 2) ? C_BRIGHT : C_GLOW);
    _ss_color(g_fd, col, C_BG);
    for (i = 0; i < 8; i++) {
        j = (i + 1) & 7;
        draw_seg(a->old_x[i], a->old_y[i], a->old_x[j], a->old_y[j]);
    }
    a->drawn = 1;
}

static void wrap_pos(x, y)
long *x, *y;
{
    long minx, maxx, miny, maxy;
    minx = (long)PLAY_LEFT  << FP_SHIFT;
    maxx = (long)PLAY_RIGHT << FP_SHIFT;
    miny = (long)PLAY_TOP   << FP_SHIFT;
    maxy = (long)PLAY_BOT   << FP_SHIFT;
    if (*x < minx) *x = maxx;
    else if (*x > maxx) *x = minx;
    if (*y < miny) *y = maxy;
    else if (*y > maxy) *y = miny;
}

static void fire_bullet()
{
    int i, ca, sa;
    if (!ship.alive) return;
    for (i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) {
            ca = icos(ship.angle);
            sa = isin(ship.angle);
            bullets[i].active = 1;
            bullets[i].drawn  = 0;
            bullets[i].x      = ship.x + ((long)ca * 14);
            bullets[i].y      = ship.y + ((long)sa * 14);
            bullets[i].vx     = ship.vx + ((long)ca * 7);
            bullets[i].vy     = ship.vy + ((long)sa * 7);
            bullets[i].life   = 42;
            return;
        }
    }
}

static void draw_gameover_banner()
{
    _ss_color(g_fd, C_HOT, C_BG);
    _ss_tmov(g_fd, WIN_W / 2 - 48, WIN_H / 2 - 14);
    write(g_fd, "GAME OVER", 9);
    _ss_color(g_fd, C_BRIGHT, C_BG);
    _ss_tmov(g_fd, WIN_W / 2 - 110, WIN_H / 2 + 8);
    write(g_fd, "PRESS R: RESTART   Q: QUIT", 26);
}

static int handle_input()
{
    char ch;
    ship.thrust = 0;

    while (_gs_rdy(g_fd) > 0) {
        if (read(g_fd, &ch, 1) != 1)
            break;
        if (ch == 'q' || ch == 'Q' || ch == 0x1b)
            return 1;
        if (ch == 'p' || ch == 'P') {
            g_paused = !g_paused;
            continue;
        }
        if (g_gameover) {
            if (ch == 'r' || ch == 'R' || ch == ' ' || ch == '\r')
                reset_game();
            continue;
        }
        if (g_paused) continue;

        if (ch == 'a' || ch == 'A' || ch == 'j' || ch == 'J' || ch == 0x02) {
            ship.angle = (ship.angle - 3) & 63;
        } else if (ch == 'd' || ch == 'D' || ch == 'l' || ch == 'L' || ch == 0x06) {
            ship.angle = (ship.angle + 3) & 63;
        } else if (ch == 'w' || ch == 'W' || ch == 'i' || ch == 'I' || ch == 0x10) {
            ship.vx += ((long)icos(ship.angle) * 3) >> 2;
            ship.vy += ((long)isin(ship.angle) * 3) >> 2;
            if (ship.vx >  1600) ship.vx =  1600;
            if (ship.vx < -1600) ship.vx = -1600;
            if (ship.vy >  1600) ship.vy =  1600;
            if (ship.vy < -1600) ship.vy = -1600;
            ship.thrust = 1;
        } else if (ch == ' ' || ch == 'f' || ch == 'F' || ch == '\r') {
            fire_bullet();
        } else if (ch == 'h' || ch == 'H' || ch == 's' || ch == 'S' || ch == 0x0e) {
            if (ship.alive) {
                spawn_sparks(ship.x, ship.y, 10, 18);
                ship.x  = (long)(PLAY_LEFT + 40 + (int)(rnd() % (PLAY_RIGHT - PLAY_LEFT - 80))) << FP_SHIFT;
                ship.y  = (long)(PLAY_TOP  + 40 + (int)(rnd() % (PLAY_BOT  - PLAY_TOP  - 80))) << FP_SHIFT;
                ship.vx = 0;
                ship.vy = 0;
                spawn_sparks(ship.x, ship.y, 10, 18);
            }
        }
    }
    return 0;
}

static void step_world()
{
    int i, j, active_asts;
    int ax, ay, bx, by, dx, dy, r, sz, sx, sy, tx, ty, col;
    long lx, ly;

    active_asts = 0;

    /* 1. Erase previous frame vectors */
    erase_ship();
    for (i = 0; i < MAX_AST; i++)
        erase_asteroid(&asts[i]);
    for (i = 0; i < MAX_BULLETS; i++) {
        if (bullets[i].drawn) {
            _ss_color(g_fd, C_BG, C_BG);
            draw_seg(bullets[i].ox1, bullets[i].oy1, bullets[i].ox2, bullets[i].oy2);
            bullets[i].drawn = 0;
        }
    }
    for (i = 0; i < MAX_SPARKS; i++) {
        if (sparks[i].drawn) {
            _ss_color(g_fd, C_BG, C_BG);
            _ss_mvabs(g_fd, sparks[i].ox, sparks[i].oy);
            _ss_line(g_fd, 1, 0);
            sparks[i].drawn = 0;
        }
    }

    /* 2. Update ship */
    if (ship.alive) {
        ship.x += ship.vx;
        ship.y += ship.vy;
        ship.vx = (ship.vx * 63) / 64;
        ship.vy = (ship.vy * 63) / 64;
        wrap_pos(&ship.x, &ship.y);
        if (ship.invuln > 0) ship.invuln--;
    } else if (!g_gameover) {
        if (ship.respawn > 0) {
            ship.respawn--;
        } else {
            reset_ship();
        }
    }

    /* 3. Update bullets */
    for (i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) continue;
        bullets[i].x += bullets[i].vx;
        bullets[i].y += bullets[i].vy;
        wrap_pos(&bullets[i].x, &bullets[i].y);
        if (--bullets[i].life <= 0)
            bullets[i].active = 0;
    }

    /* 4. Update asteroids & collisions */
    for (i = 0; i < MAX_AST; i++) {
        if (!asts[i].active) continue;
        asts[i].x += asts[i].vx;
        asts[i].y += asts[i].vy;
        if ((g_frame & 1) == 0)
            asts[i].angle = (asts[i].angle + asts[i].rot_vel) & 63;
        wrap_pos(&asts[i].x, &asts[i].y);
        ax = (int)(asts[i].x >> FP_SHIFT);
        ay = (int)(asts[i].y >> FP_SHIFT);

        /* Bullet vs asteroid */
        for (j = 0; j < MAX_BULLETS; j++) {
            if (!bullets[j].active) continue;
            bx = (int)(bullets[j].x >> FP_SHIFT);
            by = (int)(bullets[j].y >> FP_SHIFT);
            dx = bx - ax; dy = by - ay;
            r  = asts[i].radius + 3;
            if (dx * dx + dy * dy <= r * r) {
                sz = asts[i].size;
                lx = asts[i].x; ly = asts[i].y;
                bullets[j].active = 0;
                asts[i].active = 0;
                g_score += (sz == 3) ? 20 : ((sz == 2) ? 50 : 100);
                if (g_score > g_hiscore) g_hiscore = g_score;
                g_hud_dirty = 1;
                spawn_sparks(lx, ly, 8 + sz * 3, 22);
                if (sz > 1) {
                    spawn_asteroid(lx, ly, sz - 1);
                    spawn_asteroid(lx, ly, sz - 1);
                }
                break;
            }
        }
        if (!asts[i].active) continue;
        active_asts++;

        /* Ship vs asteroid */
        if (ship.alive && ship.invuln == 0) {
            sx = (int)(ship.x >> FP_SHIFT);
            sy = (int)(ship.y >> FP_SHIFT);
            dx = sx - ax; dy = sy - ay;
            r  = asts[i].radius + 8;
            if (dx * dx + dy * dy <= r * r) {
                spawn_sparks(ship.x, ship.y, 24, 28);
                ship.alive = 0;
                ship.respawn = 45;
                g_lives--;
                g_hud_dirty = 1;
                if (g_lives <= 0) {
                    g_gameover = 1;
                }
            }
        }
    }

    if (active_asts == 0 && !g_gameover) {
        g_wave++;
        g_hud_dirty = 1;
        spawn_wave(g_wave);
    }

    /* 5. Update sparks */
    for (i = 0; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) continue;
        sparks[i].x += sparks[i].vx;
        sparks[i].y += sparks[i].vy;
        sparks[i].vx = (sparks[i].vx * 15) / 16;
        sparks[i].vy = (sparks[i].vy * 15) / 16;
        if (--sparks[i].life <= 0)
            sparks[i].active = 0;
    }

    /* 6. Redraw stars, border, HUD, and active vectors */
    if ((g_frame & 3) == 0)
        draw_stars();
    if ((g_frame & 15) == 0)
        draw_frame_border();
    draw_hud();

    for (i = 0; i < MAX_AST; i++)
        draw_asteroid(&asts[i]);

    for (i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) continue;
        bx = (int)(bullets[i].x >> FP_SHIFT);
        by = (int)(bullets[i].y >> FP_SHIFT);
        tx = bx - (int)(bullets[i].vx >> 7);
        ty = by - (int)(bullets[i].vy >> 7);
        _ss_color(g_fd, C_HOT, C_BG);
        draw_seg(bx, by, tx, ty);
        bullets[i].ox1 = bx; bullets[i].oy1 = by;
        bullets[i].ox2 = tx; bullets[i].oy2 = ty;
        bullets[i].drawn = 1;
    }

    for (i = 0; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) continue;
        sx = clamp_x((int)(sparks[i].x >> FP_SHIFT));
        sy = clamp_y((int)(sparks[i].y >> FP_SHIFT));
        if (sparks[i].life > sparks[i].max_life * 3 / 4)      col = C_HOT;
        else if (sparks[i].life > sparks[i].max_life / 2)     col = C_GLOW;
        else if (sparks[i].life > sparks[i].max_life / 4)     col = C_MED;
        else                                                  col = C_GRID;
        _ss_color(g_fd, col, C_BG);
        _ss_mvabs(g_fd, sx, sy);
        _ss_line(g_fd, 1, 0);
        sparks[i].ox = sx; sparks[i].oy = sy;
        sparks[i].drawn = 1;
    }

    draw_ship();

    if (g_gameover)
        draw_gameover_banner();
}

main()
{
    WINDOW *w;
    struct sgbuf sg_orig, sg_raw;
    CURS_PAR nocurs;
    char wname[32];
    char *p;
    int i, quit;

    quit = 0;
    p = (char *)&nocurs;
    for (i = 0; i < (int)sizeof(nocurs); i++) p[i] = 0;

    sprintf(wname, "Asteroids.%d", getpid());

    set_p_ownd(W_BORDER | W_CLIP, 0, 0, NULL);
    w = open_window(wname, 140, 80, WIN_W - 1, WIN_H - 1, 8, C_BG, "hp216", &nocurs);
    if (w == NULL) {
        w = open_window(wname, 140, 80, WIN_W - 1, WIN_H - 1, 8, C_BG, "fntascii", &nocurs);
    }
    if (w == NULL) {
        fprintf(stderr, "asteroids: can't open window (err %d)\n", errno);
        exit(errno);
    }
    g_fd = w->fd;

    _gs_opt(g_fd, &sg_orig);
    sg_raw = sg_orig;
    sg_raw.sg_echo   = 0;
    sg_raw.sg_pause  = 0;
    sg_raw.sg_bspch  = 0;
    sg_raw.sg_dlnch  = 0;
    sg_raw.sg_eorch  = 0;
    sg_raw.sg_eofch  = 0;
    sg_raw.sg_rlnch  = 0;
    sg_raw.sg_dulnch = 0;
    sg_raw.sg_psch   = 0;
    sg_raw.sg_kbich  = 0;
    sg_raw.sg_kbach  = 0;
    _ss_opt(g_fd, &sg_raw);

    setup_palette(g_fd);
    reset_game();

    while (!quit) {
        quit = handle_input();
        if (!quit && !g_paused) {
            step_world();
            g_frame++;
        }
        tsleep(3);
    }

    _ss_opt(g_fd, &sg_orig);
    close_window(w);
    exit(0);
}
