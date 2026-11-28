//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   test_i82786_stage1.c                                                           Ver. 1.00
// Owner:  AF
// Desc.:  Unit-Tests fuer Stufe 1 des Intel A82786 Emulator-Devices:
//         Reset, BIU + Write-Protect, 128-B Register, VRAM, DP LD/DMP + LP/WP,
//         IRQ-Verknuepfung, IMS-G170 CLUT und Cursor-Tracking.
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

static uint8_t g_vram[1024u * 1024u]; /* 1 MB statisch (kein malloc) */

static void test_reset_and_biu(void) {
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* Reset-Zustand laut Intel Manual */
    CHECK((i82786_read16(&dev, I82786_REG_GP_STATUS) & I82786_GSTAT_GPOLL) != 0);
    CHECK(i82786_read16(&dev, I82786_REG_BIU_CTRL) == 0);
    CHECK(i82786_read16(&dev, I82786_REG_DP_STATUS) == 0);
    CHECK(i82786_irq_pending(&dev) == 0);

    /* BIU-Register schreiben & lesen */
    i82786_write16(&dev, I82786_REG_RELOC,     0xFE01u);
    i82786_write16(&dev, I82786_REG_REFRESH,   18u);
    i82786_write16(&dev, I82786_REG_DRAM_CTRL, 0x003Du);
    i82786_write16(&dev, I82786_REG_DISP_PRIO, 0x003Eu);
    CHECK(i82786_read16(&dev, I82786_REG_RELOC)     == 0xFE01u);
    CHECK(i82786_read16(&dev, I82786_REG_REFRESH)   == 18u);
    CHECK(i82786_read16(&dev, I82786_REG_DRAM_CTRL) == 0x003Du);
    CHECK(i82786_read16(&dev, I82786_REG_DISP_PRIO) == 0x003Eu);

    /* WP1 schuetzt andere BIU-Register, laesst aber WP1/WP2 aenderbar */
    i82786_write16(&dev, I82786_REG_BIU_CTRL, I82786_BIU_BCP | I82786_BIU_WP1);
    i82786_write16(&dev, I82786_REG_REFRESH,  5u);
    CHECK(i82786_read16(&dev, I82786_REG_REFRESH) == 18u); /* blockiert */

    /* WP2 sperrt komplett bis Reset */
    i82786_write16(&dev, I82786_REG_BIU_CTRL, I82786_BIU_WP2);
    i82786_write16(&dev, I82786_REG_BIU_CTRL, 0);
    CHECK((i82786_read16(&dev, I82786_REG_BIU_CTRL) & I82786_BIU_WP2) != 0);

    /* Reset hebt WP2 wieder auf */
    i82786_reset(&dev);
    CHECK(i82786_read16(&dev, I82786_REG_BIU_CTRL) == 0);
}

static void test_vram_window(void) {
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);
    dev.display_dirty = 0;

    i82786_write32(&dev, 0x1000u, 0x12345678u);
    CHECK(dev.display_dirty == 1);
    CHECK(i82786_read32(&dev, 0x1000u) == 0x12345678u);
    CHECK(i82786_read16(&dev, 0x1000u) == 0x1234u);
    CHECK(i82786_read8(&dev,  0x1003u) == 0x78u);
}

static void test_dp_commands_and_irq(void) {
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* 42-Wort DCB-Image im VRAM ab 0x2000 anlegen (angelehnt an V3.3 g.a) */
    uint16_t dcb_src[I82786_DCB_WORDS];
    memset(dcb_src, 0, sizeof(dcb_src));
    dcb_src[I82786_DCB_VSTAT]     = I82786_VSTAT_DSPON | I82786_VSTAT_CSRON;
    dcb_src[I82786_DCB_INTMSK]    = (uint16_t)(~I82786_DPSTAT_FRI & 0xFFu); /* nur FRI an */
    dcb_src[I82786_DCB_FRINT]     = 2u;    /* alle 3 Frames */
    dcb_src[I82786_DCB_HSYNC_STP] = 60u;
    dcb_src[I82786_DCB_HFLD_STRT] = 180u;
    dcb_src[I82786_DCB_HFLD_STP]  = 180u + 768u;
    dcb_src[I82786_DCB_LINE_LEN]  = 960u;
    dcb_src[I82786_DCB_VFLD_STRT] = 28u;
    dcb_src[I82786_DCB_VFLD_STP]  = 28u + 512u;
    dcb_src[I82786_DCB_FRAME_LEN] = 555u;
    dcb_src[I82786_DCB_FLD_COLOR] = 0x00FCu;
    dcb_src[I82786_DCB_BDR_COLOR] = 0x00FDu;
    dcb_src[I82786_DCB_CSR_MODE]  = 0xA0FEu;
    dcb_src[I82786_DCB_CSR_X]     = 240u;
    dcb_src[I82786_DCB_CSR_Y]     = 400u;
    dcb_src[I82786_DCB_CSR_PAT0]  = 0x8000u;

    for (unsigned i = 0; i < I82786_DCB_WORDS; i++) {
        i82786_write16(&dev, 0x2000u + i * 2u, dcb_src[i]);
    }

    /* LD_ALL mit WP=1 ausfuehren -> erster LD_ALL laedt alle CRT-Timings */
    i82786_write16(&dev, I82786_REG_DP_PARAM1, 0x2000u);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 0x0000u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE,
                   (uint16_t)((I82786_DP_OP_LD_ALL << 8) | I82786_DP_WP));

    /* ECL muss gesetzt sein */
    CHECK((i82786_read16(&dev, I82786_REG_DP_OPCODE) & I82786_DP_ECL) != 0);
    CHECK((i82786_read16(&dev, I82786_REG_DP_STATUS) & I82786_DPSTAT_ECL) != 0);
    /* Nach dem Lesen ist ECL in DPStatus geloescht */
    CHECK((i82786_read16(&dev, I82786_REG_DP_STATUS) & I82786_DPSTAT_ECL) == 0);

    /* DMP_ALL nach 0x3000 und komplett vergleichen */
    i82786_write16(&dev, I82786_REG_DP_PARAM1, 0x3000u);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 0x0000u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_DMP_ALL << 8));
    for (unsigned i = 0; i < I82786_DCB_WORDS; i++) {
        CHECK(i82786_read16(&dev, 0x3000u + i * 2u) == dcb_src[i]);
    }

    /* WP-Schutz pruefen: LD_REG auf LINE_LEN mit WP=1 darf nicht aendern */
    i82786_write16(&dev, I82786_REG_DP_PARAM1, I82786_DCB_LINE_LEN);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 1234u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE,
                   (uint16_t)((I82786_DP_OP_LD_REG << 8) | I82786_DP_WP));
    i82786_write16(&dev, I82786_REG_DP_PARAM1, I82786_DCB_LINE_LEN);
    i82786_write16(&dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_DMP_REG << 8));
    CHECK(i82786_read16(&dev, I82786_REG_DP_PARAM2) == 960u);

    /* Cursor-Tracking pruefen (0-basierte Bildschirmkoordinaten = CSR - FldStrt) */
    i82786_cursor_t csr;
    i82786_get_cursor(&dev, &csr);
    CHECK(csr.enabled == 1 &&
          csr.x == (uint16_t)(240u - dcb_src[I82786_DCB_HFLD_STRT]) &&
          csr.y == (uint16_t)(400u - dcb_src[I82786_DCB_VFLD_STRT]));
    CHECK(csr.pattern[0] == 0x8000u && csr.pos_gen > 0 && csr.shape_gen > 0);

    /* Frame-Interrupt alle 3 VSYNCs (Frint = 2) */
    CHECK(i82786_irq_pending(&dev) == 0);
    i82786_vsync_tick(&dev);
    CHECK(i82786_irq_pending(&dev) == 0);
    i82786_vsync_tick(&dev);
    CHECK(i82786_irq_pending(&dev) == 0);
    i82786_vsync_tick(&dev);
    CHECK(i82786_irq_pending(&dev) == 1);
    CHECK((i82786_read16(&dev, I82786_REG_BIU_CTRL) & I82786_BIU_DI) != 0);
    /* Lesen von DPStatus loescht FRI und deaktiviert IRQ */
    CHECK((i82786_read16(&dev, I82786_REG_DP_STATUS) & I82786_DPSTAT_FRI) != 0);
    CHECK(i82786_irq_pending(&dev) == 0);

    /* Unbekannter DP-Opcode setzt RCD */
    i82786_write16(&dev, I82786_REG_DP_OPCODE, 0xFF00u);
    CHECK((i82786_read16(&dev, I82786_REG_DP_STATUS) & I82786_DPSTAT_RCD) != 0);
}

static void test_clut(void) {
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* Default stride = 2 -> WADDR=+0, DATA=+2, MASK=+4, RADDR=+6 ab 0x80 */
    uint32_t gen0 = dev.clut_gen;
    i82786_write8(&dev, 0x80u + 0u, 10u);  /* Index 10 */
    i82786_write8(&dev, 0x80u + 2u, 63u);  /* R = max (6-Bit) -> 0xFF */
    i82786_write8(&dev, 0x80u + 2u, 32u);  /* G = 32 -> 0x82 */
    i82786_write8(&dev, 0x80u + 2u,  0u);  /* B = 0  -> 0x00, auto-inc -> 11 */

    CHECK(dev.clut_gen == gen0 + 1u);
    CHECK(dev.clut_waddr == 11u);
    CHECK(dev.clut_rgb[10][0] == 0xFFu);
    CHECK(dev.clut_rgb[10][1] == 0x82u);
    CHECK(dev.clut_rgb[10][2] == 0x00u);

    /* Read-Back ueber RADDR + DATA */
    i82786_write8(&dev, 0x80u + 6u, 10u);
    CHECK(i82786_read8(&dev, 0x80u + 2u) == 63u);
    CHECK(i82786_read8(&dev, 0x80u + 2u) == 32u);
    CHECK(i82786_read8(&dev, 0x80u + 2u) ==  0u);
}

int main(void) {
    test_reset_and_biu();
    test_vram_window();
    test_dp_commands_and_irq();
    test_clut();

    if (g_failures == 0) {
        printf("i82786 stage1 tests: ALL PASSED\n");
        return 0;
    }
    fprintf(stderr, "i82786 stage1 tests: %d FAILED\n", g_failures);
    return 1;
}
