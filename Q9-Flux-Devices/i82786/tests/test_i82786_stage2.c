//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   test_i82786_stage2.c                                                           Ver. 1.00
// Owner:  AF
// Desc.:  Unit-Tests fuer Stufe 2 (Display-Processor-Kompositor):
//         - Strip- & Tile-Descriptoren (8 bpp, 4 bpp, 1 bpp + Pad-Bits, Field-Tile, C-Bit)
//         - 1-px Borders (T/B/L/R)
//         - StartBit/StopBit Pixel-Genauigkeit
//         - ZoomX / ZoomY (2x2)
//         - Min/Max-Dirty-Erfassung (inkl. 0-Byte-Delta bei Offscreen-Schreibzugriff)
//         - Hardware-Cursor (getrennt per Telegramm vs. sw_cursor-Fallback)
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-27│ 1.00 │ Erster Wurf                                                            │ Ida
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include <stdio.h>
#include <string.h>
#include "i82786.h"

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

static uint8_t g_vram[512u * 1024u];
static uint8_t g_scanout[64u * 64u];

static void write_dcb(i82786_t *dev, uint32_t dcb_addr, const uint16_t dcb[I82786_DCB_WORDS]) {
    for (unsigned i = 0; i < I82786_DCB_WORDS; i++) {
        i82786_write16(dev, dcb_addr + i * 2u, dcb[i]);
    }
    i82786_write16(dev, I82786_REG_DP_PARAM1, (uint16_t)(dcb_addr & 0xFFFFu));
    i82786_write16(dev, I82786_REG_DP_PARAM2, (uint16_t)(dcb_addr >> 16));
    i82786_write16(dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_LD_ALL << 8));
}

static void write_strip_hdr(i82786_t *dev, uint32_t addr, uint16_t lines,
                            uint32_t next_addr, uint16_t num_tiles, int c_bit) {
    i82786_write16(dev, addr + 0u, (uint16_t)(lines - 1u));
    i82786_write16(dev, addr + 2u, (uint16_t)(next_addr & 0xFFFEu));
    i82786_write16(dev, addr + 4u, (uint16_t)((next_addr >> 16) & 0x3Fu));
    i82786_write16(dev, addr + 6u, (uint16_t)(((num_tiles - 1u) & 0x0Fu) |
                                              (c_bit ? I82786_STRIP_C_BIT : 0u)));
}

static void write_tile(i82786_t *dev, uint32_t addr, uint16_t bm_width, uint32_t mem_addr,
                       uint8_t bpp, uint8_t start_bit, uint8_t stop_bit,
                       uint16_t fetch_bytes, uint16_t flags) {
    uint16_t w3 = (uint16_t)(((uint16_t)bpp << 8) | ((uint16_t)start_bit << 4) | stop_bit);
    i82786_write16(dev, addr + 0u,  bm_width);
    i82786_write16(dev, addr + 2u,  (uint16_t)(mem_addr & 0xFFFEu));
    i82786_write16(dev, addr + 4u,  (uint16_t)((mem_addr >> 16) & 0x3Fu));
    i82786_write16(dev, addr + 6u,  w3);
    i82786_write16(dev, addr + 8u,  (uint16_t)(fetch_bytes - 2u));
    i82786_write16(dev, addr + 10u, flags);
}

static void write_field_tile(i82786_t *dev, uint32_t addr, uint16_t pixels, uint16_t flags) {
    i82786_write16(dev, addr + 0u,  0u);
    i82786_write16(dev, addr + 2u,  0u);
    i82786_write16(dev, addr + 4u,  0u);
    i82786_write16(dev, addr + 6u,  (uint16_t)((pixels - 1u) & 0x0FFFu));
    i82786_write16(dev, addr + 8u,  0u);
    i82786_write16(dev, addr + 10u, (uint16_t)(flags | I82786_TILE_FIELD));
}

static void test_strips_borders_bpp_and_dirty(void) {
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);
    memset(g_scanout, 0, sizeof(g_scanout));

    /* 16x12 Bildschirm, FldColor=0xAA, BdrColor=0xFF, 4bppPad=0x40, 1bppPad=0x10 */
    uint16_t dcb[I82786_DCB_WORDS];
    memset(dcb, 0, sizeof(dcb));
    dcb[I82786_DCB_VSTAT]     = I82786_VSTAT_DSPON;
    dcb[I82786_DCB_HFLD_STRT] = 10u;
    dcb[I82786_DCB_HFLD_STP]  = 26u; /* Breite = 16 */
    dcb[I82786_DCB_VFLD_STRT] = 4u;
    dcb[I82786_DCB_VFLD_STP]  = 16u; /* Hoehe  = 12 */
    dcb[I82786_DCB_DSC_PTR_L] = 0x1000u;
    dcb[I82786_DCB_FLD_COLOR] = 0x00AAu;
    dcb[I82786_DCB_BDR_COLOR] = 0x00FFu;
    dcb[I82786_DCB_PAD_1BPP]  = 0x0010u;
    dcb[I82786_DCB_PAD_4BPP]  = 0x0040u;
    dcb[I82786_DCB_ZOOM]      = 0x0101u; /* 2x2 Zoom (ZoomX=1, ZoomY=1) */
    write_dcb(&dev, 0x0800u, dcb);

    uint32_t w = 0, h = 0;
    i82786_get_display_size(&dev, &w, &h);
    CHECK(w == 16u && h == 12u);

    /* Fenster 1 (8 bpp, 4x4 Pixel ab VRAM 0x4000) */
    for (uint32_t y = 0; y < 4u; y++) {
        for (uint32_t x = 0; x < 4u; x++) {
            i82786_write8(&dev, 0x4000u + y * 4u + x, (uint8_t)(0x20u + y * 4u + x));
        }
    }
    /* Fenster 2 (4 bpp, 4 Pixel = 2 Bytes pro Zeile ab VRAM 0x5000): Nibbles 1,2,3,4 */
    for (uint32_t y = 0; y < 4u; y++) {
        i82786_write16(&dev, 0x5000u + y * 2u, 0x1234u);
    }
    /* Fenster 3 (1 bpp, 2x2 gezoomt auf 4x4 ab VRAM 0x6000): Bits 10 -> 1100 */
    i82786_write16(&dev, 0x6000u, 0x8000u); /* Zeile 0: Pixel 0 = 1, Pixel 1 = 0 */
    i82786_write16(&dev, 0x6002u, 0x4000u); /* Zeile 1: Pixel 0 = 0, Pixel 1 = 1 */

    /* Strip 1 (Zeilen 0..3): [4px 8bpp mit TBLR-Border] [4px Field] [4px 4bpp] */
    write_strip_hdr(&dev, 0x1000u, 4u, 0x1100u, 3u, 0);
    write_tile(&dev, 0x1008u, 4u, 0x4000u, 8u, 15u, 0u, 4u,
               I82786_TILE_BORDER_T | I82786_TILE_BORDER_B |
               I82786_TILE_BORDER_L | I82786_TILE_BORDER_R);
    write_field_tile(&dev, 0x1014u, 4u, 0u);
    write_tile(&dev, 0x1020u, 2u, 0x5000u, 4u, 15u, 0u, 2u, 0u);

    /* Strip 2 (Zeilen 4..7): [4px 1bpp mit 2x2 Zoom], C=1 -> Zeilen 8..11 FldColor */
    write_strip_hdr(&dev, 0x1100u, 4u, 0u, 1u, 1);
    write_tile(&dev, 0x1108u, 2u, 0x6000u, 1u, 15u, 14u, 2u, I82786_TILE_ZOOM);

    i82786_dirty_rect_t dirty;
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1);
    CHECK(dirty.min_x == 0 && dirty.min_y == 0 && dirty.max_x == 15 && dirty.max_y == 11);

    /* Strip 1 / Fenster 1: Rahmen aussen 0xFF, Innenpixel (1,1) = 0x25 */
    CHECK(g_scanout[0 * 16 + 0] == 0xFFu);
    CHECK(g_scanout[0 * 16 + 3] == 0xFFu);
    CHECK(g_scanout[3 * 16 + 0] == 0xFFu);
    CHECK(g_scanout[1 * 16 + 1] == 0x25u);
    CHECK(g_scanout[2 * 16 + 2] == 0x2Au);

    /* Strip 1 / Field-Tile (x=4..7) = 0xAA */
    CHECK(g_scanout[1 * 16 + 5] == 0xAAu);

    /* Strip 1 / 4bpp-Tile (x=8..11) + 4bppPad 0x40 -> 0x41, 0x42, 0x43, 0x44 */
    CHECK(g_scanout[1 * 16 + 8]  == 0x41u);
    CHECK(g_scanout[1 * 16 + 9]  == 0x42u);
    CHECK(g_scanout[1 * 16 + 10] == 0x43u);
    CHECK(g_scanout[1 * 16 + 11] == 0x44u);

    /* Strip 1 / Rest rechts (x=12..15) = 0xAA */
    CHECK(g_scanout[1 * 16 + 14] == 0xAAu);

    /* Strip 2 / 1bpp 2x2 Zoom (y=4..7, x=0..3) + 1bppPad 0x10 -> 0x11 / 0x10 */
    CHECK(g_scanout[4 * 16 + 0] == 0x11u);
    CHECK(g_scanout[4 * 16 + 1] == 0x11u);
    CHECK(g_scanout[5 * 16 + 1] == 0x11u);
    CHECK(g_scanout[4 * 16 + 2] == 0x10u);
    CHECK(g_scanout[6 * 16 + 2] == 0x11u);
    CHECK(g_scanout[7 * 16 + 3] == 0x11u);

    /* C-Bit Restzeilen (y=8..11) = 0xAA */
    CHECK(g_scanout[10 * 16 + 7] == 0xAAu);

    /* Min/Max-Dirty-Test 1: Offscreen-VRAM beschreiben -> 0 Pixel geaendert! */
    i82786_write8(&dev, 0x9000u, 0x77u);
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 0);

    /* Min/Max-Dirty-Test 2: Einzelnes sichtbares Pixel (1,1) in Fenster 1 aendern */
    i82786_write8(&dev, 0x4000u + 1u * 4u + 1u, 0x99u);
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1);
    CHECK(dirty.min_x == 1 && dirty.max_x == 1 && dirty.min_y == 1 && dirty.max_y == 1);
    CHECK(g_scanout[1 * 16 + 1] == 0x99u);
}

static void test_cursor_separation_vs_fallback(void) {
    i82786_t dev;
    i82786_config_t cfg = i82786_default_config();
    cfg.sw_cursor = 0; /* Getrennter Hardware-Cursor (Default) */
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), &cfg) == 0);

    uint16_t dcb[I82786_DCB_WORDS];
    memset(dcb, 0, sizeof(dcb));
    dcb[I82786_DCB_VSTAT]     = I82786_VSTAT_DSPON | I82786_VSTAT_CSRON;
    dcb[I82786_DCB_HFLD_STRT] = 0u;
    dcb[I82786_DCB_HFLD_STP]  = 16u;
    dcb[I82786_DCB_VFLD_STRT] = 0u;
    dcb[I82786_DCB_VFLD_STP]  = 16u;
    dcb[I82786_DCB_DSC_PTR_L] = 0x1000u;
    dcb[I82786_DCB_FLD_COLOR] = 0x0010u;
    dcb[I82786_DCB_CSR_MODE]  = (uint16_t)(I82786_CSR_TRANSPARENT | 0x00EEu);
    dcb[I82786_DCB_CSR_X]     = 4u;
    dcb[I82786_DCB_CSR_Y]     = 4u;
    dcb[I82786_DCB_CSR_PAT0]  = 0x8000u; /* einzelnes Pixel oben links */
    write_dcb(&dev, 0x0800u, dcb);
    write_strip_hdr(&dev, 0x1000u, 16u, 0u, 1u, 1);
    write_field_tile(&dev, 0x1008u, 16u, 0u);

    i82786_dirty_rect_t dirty;
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    /* Bei sw_cursor=0 darf der Cursor NICHT in g_scanout eingebrannt sein */
    CHECK(g_scanout[4 * 16 + 4] == 0x10u);

    /* Cursor bewegen -> display_dirty bleibt 0, aber cursor.pos_gen steigt */
    i82786_cursor_t c1, c2;
    i82786_get_cursor(&dev, &c1);
    i82786_write16(&dev, I82786_REG_DP_PARAM1, I82786_DCB_CSR_X);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 7u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_LD_REG << 8));
    i82786_get_cursor(&dev, &c2);
    CHECK(c2.x == 7u && c2.pos_gen == c1.pos_gen + 1u);
    CHECK(dev.display_dirty == 0);

    /* Fallback sw_cursor=1 pruefen */
    dev.cfg.sw_cursor = 1;
    dev.display_dirty = 1;
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1 && dirty.min_x == 7 && dirty.max_x == 7 &&
          dirty.min_y == 4 && dirty.max_y == 4);
    CHECK(g_scanout[4 * 16 + 7] == 0xEEu);
}

int main(void) {
    test_strips_borders_bpp_and_dirty();
    test_cursor_separation_vs_fallback();

    if (g_failures == 0) {
        printf("i82786 stage2 tests: ALL PASSED\n");
        return 0;
    }
    fprintf(stderr, "i82786 stage2 tests: %d FAILED\n", g_failures);
    return 1;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF test_i82786_stage2.c                                                               Ver. 1.00
//────────────────────────────────────────────────────────────────────────────────────────────────
