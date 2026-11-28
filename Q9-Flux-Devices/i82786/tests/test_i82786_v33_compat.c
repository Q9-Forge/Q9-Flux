//-------------------------------------------------------------------------------------------------
// File:        test_i82786_v33_compat.c
//
// Description: Integration test verifying exact VCS OS-9 Windows V3.3 (1991) hardware access
//              sequences against the Intel A82786 device:
//              - BIU 8-bit -> 16-bit switch sequence from V3.3 OBJS/gdp (+$05=0x30, +$04=0x00)
//              - Full 768x512 DCB timing and 16x16 arrow cursor from V3.3 GDP/IO/g.a
//              - Two overlapping hardware windows (strips + tiles) drawn by the GP command queue
//              - Tight min/max dirty rect and separate hardware cursor tracking
// Owner:       afoe / ida
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Initial Version: VCS OS-9 Windows V3.3 compatibility integration test    | ida
//---------+-----+--------------------------------------------------------------------------+------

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

static uint8_t g_vram[2u * 1024u * 1024u];   /* 2 MB VRAM (matches V1.03/V3.3) */
static uint8_t g_scanout[768u * 512u];       /* 768x512 8-bpp scanout buffer   */

//-------------------------------------------------------------------------------------------------
// Function:    emit16
// Description: Write a 16-bit word to VRAM at *pc and advance *pc by 2.
// Parameter:   i82786_t *dev                           device state
//              uint32_t *pc                            current VRAM byte address
//              uint16_t val                            16-bit word to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void emit16(i82786_t *dev, uint32_t *pc, uint16_t val)
{
    i82786_write16(dev, *pc, val);
    *pc += 2u;
}

//-------------------------------------------------------------------------------------------------
// Function:    test_vcs_v33_init_and_768x512_windowing
// Description: Replay the exact BIU/DCB/CLUT initialization from VCS OS-9 Windows V3.3 (g.a and
//              OBJS/gdp), draw into a window bitmap via GP queue, and verify 768x512 DP scanout.
// Parameter:   void                                    no parameter
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void test_vcs_v33_init_and_768x512_windowing(void)
{
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);
    memset(g_scanout, 0, sizeof(g_scanout));

    /* 1. Exact V3.3 OBJS/gdp Init sequence (0x02ae..0x02c4):
     *    if (!(read16(+0x04) & BCP)) { write8(+0x05, 0x30); write8(+0x04, 0x00); write16(+0x00, 0); }
     */
    CHECK((i82786_read16(&dev, I82786_REG_BIU_CTRL) & I82786_BIU_BCP) == 0);
    i82786_write8(&dev,  0x05u, 0x30u); /* WT | BCP */
    i82786_write8(&dev,  0x04u, 0x00u);
    i82786_write16(&dev, 0x00u, 0x0000u);
    CHECK((i82786_read16(&dev, I82786_REG_BIU_CTRL) & (I82786_BIU_WT | I82786_BIU_BCP)) == 0x30u);

    /* BIU DRAM Control & Priorities from V3.3 g.a */
    i82786_write16(&dev, I82786_REG_DRAM_CTRL, 0x001Du); /* %11101  */
    i82786_write16(&dev, I82786_REG_REFRESH,   18u);
    i82786_write16(&dev, I82786_REG_DISP_PRIO, 0x003Eu); /* %111110 */
    i82786_write16(&dev, I82786_REG_GP_PRIO,   0x001Au); /* %011010 */
    i82786_write16(&dev, I82786_REG_EXT_PRIO,  0x0025u); /* %100101 */

    /* 2. Exact V3.3 g.a 768x512 Display Control Block + 16x16 arrow cursor */
    static const uint16_t arrow_pat[16] = {
        0x8000u, 0xC000u, 0xE000u, 0xF000u,
        0xF800u, 0xFC00u, 0xFE00u, 0xFF00u,
        0xF800u, 0xD800u, 0x8C00u, 0x0C00u,
        0x0600u, 0x0600u, 0x0000u, 0x0000u
    };
    uint16_t dcb[I82786_DCB_WORDS];
    memset(dcb, 0, sizeof(dcb));
    dcb[I82786_DCB_VSTAT]     = I82786_VSTAT_DSPON | I82786_VSTAT_CSRON;
    dcb[I82786_DCB_INTMSK]    = 0x00FFu;
    dcb[I82786_DCB_HSYNC_STP] = 60u;
    dcb[I82786_DCB_HFLD_STRT] = 180u;
    dcb[I82786_DCB_HFLD_STP]  = 180u + 768u;
    dcb[I82786_DCB_LINE_LEN]  = 192u + 768u;
    dcb[I82786_DCB_VSYNC_STP] = 0u;
    dcb[I82786_DCB_VFLD_STRT] = 28u;
    dcb[I82786_DCB_VFLD_STP]  = 28u + 512u;
    dcb[I82786_DCB_FRAME_LEN] = 43u + 512u;
    dcb[I82786_DCB_DSC_PTR_L] = 0x1000u;
    dcb[I82786_DCB_FLD_COLOR] = 0x00FCu;
    dcb[I82786_DCB_BDR_COLOR] = 0x00FDu;
    dcb[I82786_DCB_PAD_1BPP]  = 0x001Au;
    dcb[I82786_DCB_PAD_2BPP]  = 0x001Cu;
    dcb[I82786_DCB_CSR_MODE]  = 0xA0FEu;
    dcb[I82786_DCB_CSR_X]     = 240u;
    dcb[I82786_DCB_CSR_Y]     = 400u;
    for (unsigned i = 0; i < 16u; i++)
        dcb[I82786_DCB_CSR_PAT0 + i] = arrow_pat[i];

    for (unsigned i = 0; i < I82786_DCB_WORDS; i++)
        i82786_write16(&dev, 0x0800u + i * 2u, dcb[i]);
    i82786_write16(&dev, I82786_REG_DP_PARAM1, 0x0800u);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 0x0000u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_LD_ALL << 8));

    uint32_t w = 0, h = 0;
    i82786_get_display_size(&dev, &w, &h);
    CHECK(w == 768u && h == 512u);

    /* 3. Strip layout:
     *    Strip 1 (y = 0..49):  background field (768 px)
     *    Strip 2 (y = 50..149): [100px field] [200x100 window bitmap at 0x20000 with TBLR border]
     *    C=1 -> y = 150..511 filled with FldColor (0xFC)
     */
    i82786_write16(&dev, 0x1000u, 49u);
    i82786_write16(&dev, 0x1002u, 0x1100u);
    i82786_write16(&dev, 0x1004u, 0u);
    i82786_write16(&dev, 0x1006u, 0u); /* 1 tile */
    i82786_write16(&dev, 0x1008u, 0u);
    i82786_write16(&dev, 0x100Au, 0u);
    i82786_write16(&dev, 0x100Cu, 0u);
    i82786_write16(&dev, 0x100Eu, 767u);
    i82786_write16(&dev, 0x1010u, 0u);
    i82786_write16(&dev, 0x1012u, I82786_TILE_FIELD);

    i82786_write16(&dev, 0x1100u, 99u);
    i82786_write16(&dev, 0x1102u, 0u);
    i82786_write16(&dev, 0x1104u, 0u);
    i82786_write16(&dev, 0x1106u, (uint16_t)(1u | I82786_STRIP_C_BIT)); /* 2 tiles + C=1 */
    /* Tile 0: 100px Field */
    i82786_write16(&dev, 0x1108u, 0u);
    i82786_write16(&dev, 0x110Au, 0u);
    i82786_write16(&dev, 0x110Cu, 0u);
    i82786_write16(&dev, 0x110Eu, 99u);
    i82786_write16(&dev, 0x1110u, 0u);
    i82786_write16(&dev, 0x1112u, I82786_TILE_FIELD);
    /* Tile 1: 200x100 8-bpp window at VRAM 0x20000 with full border */
    i82786_write16(&dev, 0x1114u, 200u);
    i82786_write16(&dev, 0x1116u, 0x0000u);
    i82786_write16(&dev, 0x1118u, 0x0002u); /* 0x20000 */
    i82786_write16(&dev, 0x111Au, 0x08F0u); /* 8 bpp, start=15, stop=0 */
    i82786_write16(&dev, 0x111Cu, 198u);    /* 200 - 2 */
    i82786_write16(&dev, 0x111Eu, I82786_TILE_BORDER_T | I82786_TILE_BORDER_B |
                                  I82786_TILE_BORDER_L | I82786_TILE_BORDER_R);

    /* Initial full render (768x512) */
    i82786_dirty_rect_t dirty;
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1 && dirty.min_x == 0 && dirty.max_x == 767 &&
          dirty.min_y == 0 && dirty.max_y == 511);
    CHECK(g_scanout[0] == 0xFCu);                    /* Field background */
    CHECK(g_scanout[50u * 768u + 100u] == 0xFDu);    /* Window top-left border */
    CHECK(g_scanout[51u * 768u + 101u] == 0x00u);    /* Window interior */

    /* 4. Draw a circle inside the window via GP command queue at 0x2000 */
    uint32_t pc = 0x2000u;
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_BITMAP << 8));
    emit16(&dev, &pc, 0x0000u); emit16(&dev, &pc, 0x0002u); /* 0x20000 */
    emit16(&dev, &pc, 199u);    emit16(&dev, &pc, 99u); emit16(&dev, &pc, 8u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x4242u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 50u); emit16(&dev, &pc, 50u);
    emit16(&dev, &pc, (uint16_t)((I82786_GP_OP_CIRCLE << 8) | I82786_GP_GECL));
    emit16(&dev, &pc, 10u);

    i82786_write16(&dev, I82786_REG_GP_PARAM1, 0x2000u);
    i82786_write16(&dev, I82786_REG_GP_PARAM2, 0u);
    i82786_write16(&dev, I82786_REG_GP_OPCODE, (uint16_t)(I82786_GP_OP_LINK << 8));
    i82786_gp_step(&dev, 0);

    /* Re-render: ONLY the 21x21 circle bounding box at screen (140..160, 90..110) must be dirty! */
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1);
    CHECK(dirty.min_x == 140 && dirty.max_x == 160 && dirty.min_y == 90 && dirty.max_y == 110);
    CHECK(g_scanout[100u * 768u + 160u] == 0x42u);

    /* Verify hardware cursor state is exported in 0-based screen coords (CSR - FldStrt) */
    uint16_t exp_x = (uint16_t)(240u - dcb[I82786_DCB_HFLD_STRT]);
    uint16_t exp_y = (uint16_t)(400u - dcb[I82786_DCB_VFLD_STRT]);
    i82786_cursor_t csr;
    i82786_get_cursor(&dev, &csr);
    CHECK(csr.enabled == 1 && csr.x == exp_x && csr.y == exp_y && csr.pattern[0] == 0x8000u);

    /* 5. Verify on-board SC2661 EPCI UART mouse injection (5-byte Mouse Systems packet) */
    i82786_write8(&dev, 0x00C7u, 0x26u); /* Command reg: RxEN + RTS + DTR (TxEN=0) */
    CHECK((i82786_read8(&dev, 0x00C3u) & 0x03u) == 0u); /* TxRdy=0 (TxEN=0), RxRDY=0 */
    i82786_inject_mouse(&dev, (uint16_t)(exp_x + 12u), (uint16_t)(exp_y - 5u), 1u);
    CHECK((i82786_read8(&dev, 0x00C3u) & 0x02u) != 0u); /* RxRDY = 1 */
    CHECK(i82786_irq_pending(&dev) == 1);               /* Combined IRQ asserted */
    uint8_t pkt[5];
    for (unsigned k = 0; k < 5u; k++) {
        pkt[k] = i82786_read8(&dev, 0x00C1u);
    }
    CHECK(pkt[0] == 0x83u); /* 0x80 | active-low buttons (Left pressed -> bit 2 cleared) */
    CHECK((int8_t)pkt[1] + (int8_t)pkt[3] == 12);
    CHECK((int8_t)pkt[2] + (int8_t)pkt[4] == 5);        /* negated Y delta */
    CHECK((i82786_read8(&dev, 0x00C3u) & 0x02u) == 0u); /* FIFO drained */
}

//-------------------------------------------------------------------------------------------------
// Function:    main
// Description: Run the VCS OS-9 Windows V3.3 compatibility integration test.
// Parameter:   void                                    no parameter
// Return:      int                                     0 if all checks pass, 1 otherwise
//-------------------------------------------------------------------------------------------------
int main(void)
{
    test_vcs_v33_init_and_768x512_windowing();
    if (g_failures == 0) {
        printf("i82786 V3.3 compat test: ALL PASSED\n");
        return 0;
    }
    fprintf(stderr, "i82786 V3.3 compat test: %d FAILED\n", g_failures);
    return 1;
}
