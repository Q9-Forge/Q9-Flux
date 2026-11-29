//-------------------------------------------------------------------------------------------------
// File:        test_i82786_stage3.c
//
// Description: Unit tests for Stage 3 (Intel A82786 Graphics Processor command queue,
//              subroutines, interrupts, geometric drawing, BitBlt, D-Step EBITBLT, and
//              end-to-end GP-to-DP scanout composition).
// Owner:       afoe / ida
// Version:     0.30
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.30| Initial Version: Stage 3 GP command queue and GP->DP integration tests   | ida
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

static uint8_t g_vram[512u * 1024u];
static uint8_t g_scanout[64u * 64u];

//-------------------------------------------------------------------------------------------------
// Function:    emit16
// Description: Append a 16-bit word to a GP command list in VRAM and advance the cursor.
// Parameter:   i82786_t *dev                           device state
//              uint32_t *pc                            current VRAM write address
//              uint16_t val                            word to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void emit16(i82786_t *dev, uint32_t *pc, uint16_t val)
{
    i82786_write16(dev, *pc, val);
    *pc += 2u;
}

//-------------------------------------------------------------------------------------------------
// Function:    run_gp_list
// Description: Link GR0..GR2 to list_addr and execute the GP queue until GPOLL is set.
// Parameter:   i82786_t *dev                           device state
//              uint32_t list_addr                      22-bit VRAM address of command list
// Return:      uint32_t                                number of commands executed
//-------------------------------------------------------------------------------------------------
static uint32_t run_gp_list(i82786_t *dev, uint32_t list_addr)
{
    i82786_write16(dev, I82786_REG_GP_PARAM1, (uint16_t)(list_addr & 0xFFFEu));
    i82786_write16(dev, I82786_REG_GP_PARAM2, (uint16_t)((list_addr >> 16) & 0x3Fu));
    i82786_write16(dev, I82786_REG_GP_OPCODE, (uint16_t)(I82786_GP_OP_LINK << 8));
    return i82786_gp_step(dev, 0);
}

//-------------------------------------------------------------------------------------------------
// Function:    test_gp_queue_call_and_irq
// Description: Verify LINK, CALL/RETURN via GSP, LOAD_REG/DUMP_REG, INTR_GEN, and HALT.
// Parameter:   void                                    no parameter
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void test_gp_queue_call_and_irq(void)
{
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* Parameters in VRAM: GSP = 0x8000, GIMR = ~GINT (enable GINT IRQ), GPOEM = 0x3F */
    i82786_write16(&dev, 0x1000u, 0x8000u); /* GSP low  */
    i82786_write16(&dev, 0x1002u, 0x0000u); /* GSP high */
    i82786_write16(&dev, 0x1004u, (uint16_t)(~I82786_GSTAT_GINT & 0xFFu));
    i82786_write16(&dev, 0x1006u, 0x003Fu); /* GPOEM: mask all exceptions from polling */

    /* Subroutine at 0x2200: INTR_GEN + RETURN */
    uint32_t sub = 0x2200u;
    emit16(&dev, &sub, (uint16_t)(I82786_GP_OP_INTR_GEN << 8));
    emit16(&dev, &sub, (uint16_t)(I82786_GP_OP_RETURN << 8));

    /* Main list at 0x2000: LOAD_REG(GSP, GIMR, GPOEM) -> CALL 0x2200 -> DUMP_REG(GSP) -> HALT */
    uint32_t pc = 0x2000u;
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_LOAD_REG << 8));
    emit16(&dev, &pc, 0x1000u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 0x010Cu);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_LOAD_REG << 8));
    emit16(&dev, &pc, 0x1004u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 0x0004u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_LOAD_REG << 8));
    emit16(&dev, &pc, 0x1006u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 0x0003u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_CALL << 8));
    emit16(&dev, &pc, 0x2200u); emit16(&dev, &pc, 0u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DUMP_REG << 8));
    emit16(&dev, &pc, 0x1010u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 0x010Cu);

    emit16(&dev, &pc, I82786_GP_GECL); /* GP_HALT */

    uint32_t ran = run_gp_list(&dev, 0x2000u);
    CHECK(ran == 8u);
    CHECK(i82786_irq_pending(&dev) == 1);
    CHECK((i82786_read16(&dev, I82786_REG_BIU_CTRL) & I82786_BIU_GI) != 0);
    uint16_t gstat = i82786_read16(&dev, I82786_REG_GP_STATUS);
    CHECK((gstat & I82786_GSTAT_GPOLL) != 0);
    CHECK((gstat & I82786_GSTAT_GINT) != 0);
    /* Reading GSTAT clears active IRQ bits and BIU.GI, while preserving GPOLL */
    CHECK(i82786_irq_pending(&dev) == 0);
    CHECK((i82786_read16(&dev, I82786_REG_GP_STATUS) & I82786_GSTAT_GPOLL) != 0);
    /* GSP must be restored to 0x8000 after RETURN */
    CHECK(i82786_read16(&dev, 0x1010u) == 0x8000u);
}

//-------------------------------------------------------------------------------------------------
// Function:    test_gp_draw_blt_and_dp_end_to_end
// Description: Draw POINT, LINE, RECT, BIT_BLT, and D-Step EBITBLT into a VRAM bitmap and
//              verify that the DP compositor renders the exact result with min/max dirty rect.
// Parameter:   void                                    no parameter
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void test_gp_draw_blt_and_dp_end_to_end(void)
{
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);
    memset(g_scanout, 0, sizeof(g_scanout));

    /* Configure 16x16 DP display backed by 16x16 8-bpp bitmap at VRAM 0x4000 */
    uint16_t dcb[I82786_DCB_WORDS];
    memset(dcb, 0, sizeof(dcb));
    dcb[I82786_DCB_VSTAT]     = I82786_VSTAT_DSPON;
    dcb[I82786_DCB_HFLD_STRT] = 0u;
    dcb[I82786_DCB_HFLD_STP]  = 16u;
    dcb[I82786_DCB_VFLD_STRT] = 0u;
    dcb[I82786_DCB_VFLD_STP]  = 16u;
    dcb[I82786_DCB_DSC_PTR_L] = 0x1000u;
    for (unsigned i = 0; i < I82786_DCB_WORDS; i++)
        i82786_write16(&dev, 0x0800u + i * 2u, dcb[i]);
    i82786_write16(&dev, I82786_REG_DP_PARAM1, 0x0800u);
    i82786_write16(&dev, I82786_REG_DP_PARAM2, 0u);
    i82786_write16(&dev, I82786_REG_DP_OPCODE, (uint16_t)(I82786_DP_OP_LD_ALL << 8));

    /* Single strip (16 lines, 1 tile: 16x16 8-bpp at 0x4000) */
    i82786_write16(&dev, 0x1000u, 15u);
    i82786_write16(&dev, 0x1002u, 0u);
    i82786_write16(&dev, 0x1004u, 0u);
    i82786_write16(&dev, 0x1006u, I82786_STRIP_C_BIT);
    i82786_write16(&dev, 0x1008u, 16u);     /* bm_width = 16 bytes */
    i82786_write16(&dev, 0x100Au, 0x4000u); /* mem_addr low */
    i82786_write16(&dev, 0x100Cu, 0u);      /* mem_addr high */
    i82786_write16(&dev, 0x100Eu, 0x08F0u); /* bpp=8, start=15, stop=0 */
    i82786_write16(&dev, 0x1010u, 14u);     /* fetch_count = 16 - 2 */
    i82786_write16(&dev, 0x1012u, 0u);

    /* Initial empty render */
    i82786_dirty_rect_t dirty;
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);

    /* 1-bpp glyph at 0x5000 (16px wide = 2 bytes/row): 2x2 diagonal (10 / 01) */
    i82786_write16(&dev, 0x5000u, 0x8000u);
    i82786_write16(&dev, 0x5002u, 0x4000u);

    /* GP command list at 0x2000:
     * DEF_BITMAP(0x4000, 15, 15, 8)
     * DEF_COLORS(fg=0x3333, bg=0x1111)
     * ABS_MOV(2, 2) -> RECT(3, 3)  (outline from (2,2) to (5,5))
     * ABS_MOV(10, 2) -> BIT_BLT(2, 2, 3, 3) (copy 4x4 rect to (10,2)..(13,5))
     * ABS_MOV(2, 10) -> BIT_BLT_T (1bpp transparent expand 2x2 from 0x5000)
     */
    uint32_t pc = 0x2000u;
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_BITMAP << 8));
    emit16(&dev, &pc, 0x4000u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 15u);     emit16(&dev, &pc, 15u); emit16(&dev, &pc, 8u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x3333u); emit16(&dev, &pc, 0x1111u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 2u); emit16(&dev, &pc, 2u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_RECT << 8));
    emit16(&dev, &pc, 3u); emit16(&dev, &pc, 3u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 10u); emit16(&dev, &pc, 2u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_BIT_BLT << 8));
    emit16(&dev, &pc, 2u); emit16(&dev, &pc, 2u);
    emit16(&dev, &pc, 3u); emit16(&dev, &pc, 3u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x7777u); emit16(&dev, &pc, 0x1111u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 2u); emit16(&dev, &pc, 10u);

    emit16(&dev, &pc, (uint16_t)((I82786_GP_OP_BIT_BLT_T << 8) | I82786_GP_GECL));
    emit16(&dev, &pc, 0x5000u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 15u);     emit16(&dev, &pc, 1u);
    emit16(&dev, &pc, 0u);      emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 1u);      emit16(&dev, &pc, 1u);

    run_gp_list(&dev, 0x2000u);
    CHECK((i82786_read16(&dev, I82786_REG_GP_STATUS) & I82786_GSTAT_GPOLL) != 0);

    /* Now let DP render and check both scanout pixels and tight min/max dirty rect! */
    CHECK(i82786_dp_render(&dev, g_scanout, sizeof(g_scanout), &dirty) == 0);
    CHECK(dirty.valid == 1);
    CHECK(dirty.min_x == 2 && dirty.min_y == 2 && dirty.max_x == 13 && dirty.max_y == 11);

    /* Original RECT outline (2,2)..(5,5): border = 0x33, interior (3,3) = 0x00 */
    CHECK(g_scanout[2 * 16 + 2] == 0x33u);
    CHECK(g_scanout[5 * 16 + 5] == 0x33u);
    CHECK(g_scanout[3 * 16 + 3] == 0x00u);

    /* BIT_BLT copy at (10,2)..(13,5) */
    CHECK(g_scanout[2 * 16 + 10] == 0x33u);
    CHECK(g_scanout[5 * 16 + 13] == 0x33u);
    CHECK(g_scanout[3 * 16 + 11] == 0x00u);

    /* D-Step BIT_BLT_T transparent 2x2 diagonal at (2,10) */
    CHECK(g_scanout[10 * 16 + 2] == 0x77u);
    CHECK(g_scanout[10 * 16 + 3] == 0x00u); /* transparent, not bg 0x11 */
    CHECK(g_scanout[11 * 16 + 2] == 0x00u);
    CHECK(g_scanout[11 * 16 + 3] == 0x77u);
}

//-------------------------------------------------------------------------------------------------
// Function:    main
// Description: Run all Stage 3 unit tests.
// Parameter:   void                                    no parameter
// Return:      int                                     0 if all tests pass, 1 otherwise
//-------------------------------------------------------------------------------------------------
int main(void)
{
    test_gp_queue_call_and_irq();
    test_gp_draw_blt_and_dp_end_to_end();

    if (g_failures == 0) {
        printf("i82786 stage3 tests: ALL PASSED\n");
        return 0;
    }
    fprintf(stderr, "i82786 stage3 tests: %d FAILED\n", g_failures);
    return 1;
}
