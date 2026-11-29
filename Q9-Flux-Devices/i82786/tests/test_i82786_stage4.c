//-------------------------------------------------------------------------------------------------
// File:        test_i82786_stage4.c
//
// Description: Unit tests for Stage 4 (remaining Intel A82786 Graphics Processor commands):
//              CIRCLE, ARC_IN / ARC_EX, POLYGON, POLYLINE, INCR_POINT, CHAR_O / CHAR_T,
//              and Character Trap (GCTP).
// Owner:       afoe / ida
// Version:     0.40
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.40| Initial Version: Stage 4 GP geometry and character rendering tests       | ida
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

//-------------------------------------------------------------------------------------------------
// Function:    emit16
// Description: Append a 16-bit word to a GP command list in VRAM and advance the write cursor.
// Parameter:   i82786_t *dev                           device state
//              uint32_t *pc                            current VRAM address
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
// Description: Link GR0..GR2 to list_addr and execute until GPOLL is set.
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
// Function:    test_circle_arc_poly_and_incr
// Description: Verify CIRCLE, ARC_IN, POLYGON, POLYLINE, and INCR_POINT pixel output.
// Parameter:   void                                    no parameter
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void test_circle_arc_poly_and_incr(void)
{
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* Vertex array for POLYGON triangle at 0x3000: (+4,0), (0,+4) -> auto-closes to (0,0) */
    i82786_write16(&dev, 0x3000u, 4u); i82786_write16(&dev, 0x3002u, 0u);
    i82786_write16(&dev, 0x3004u, 0u); i82786_write16(&dev, 0x3006u, 4u);

    /* INCR_POINT array at 0x3100: 3 steps (+1,0)=0x4, (0,+1)=0x1, (+1,+1)=0x5 -> word 0x4150 */
    i82786_write16(&dev, 0x3100u, 0x4150u);

    /* 32x32 8-bpp bitmap at VRAM 0x4000 */
    uint32_t pc = 0x2000u;
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_BITMAP << 8));
    emit16(&dev, &pc, 0x4000u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 31u);     emit16(&dev, &pc, 31u); emit16(&dev, &pc, 8u);

    /* CIRCLE centered at (16, 16), radius 4, color 0x55 */
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x5555u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 16u); emit16(&dev, &pc, 16u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_CIRCLE << 8));
    emit16(&dev, &pc, 4u);

    /* ARC_IN centered at (16, 16), radius 6, only top-right quadrant [0..6, -6..0], color 0x66 */
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x6666u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ARC_IN << 8));
    emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(-6));
    emit16(&dev, &pc, 6u);
    emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 6u);

    /* POLYGON starting at (2, 2), color 0x77 */
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x7777u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 2u); emit16(&dev, &pc, 2u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_POLYGON << 8));
    emit16(&dev, &pc, 0x3000u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 2u);

    /* INCR_POINT starting at (2, 20), 3 steps, color 0x88 */
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0x8888u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 2u); emit16(&dev, &pc, 20u);
    emit16(&dev, &pc, (uint16_t)((I82786_GP_OP_INCR_POINT << 8) | I82786_GP_GECL));
    emit16(&dev, &pc, 0x3100u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 3u);

    run_gp_list(&dev, 0x2000u);

    /* Verify CIRCLE cardinal points at (16+-4, 16) and (16, 16+-4) */
    CHECK(i82786_read8(&dev, 0x4000u + 16u * 32u + 20u) == 0x55u);
    CHECK(i82786_read8(&dev, 0x4000u + 16u * 32u + 12u) == 0x55u);
    CHECK(i82786_read8(&dev, 0x4000u + 12u * 32u + 16u) == 0x55u);
    CHECK(i82786_read8(&dev, 0x4000u + 20u * 32u + 16u) == 0x55u);

    /* Verify ARC_IN drew (22, 16) & (16, 10) but NOT bottom-left (10, 16) */
    CHECK(i82786_read8(&dev, 0x4000u + 16u * 32u + 22u) == 0x66u);
    CHECK(i82786_read8(&dev, 0x4000u + 10u * 32u + 16u) == 0x66u);
    CHECK(i82786_read8(&dev, 0x4000u + 16u * 32u + 10u) == 0x00u);

    /* Verify POLYGON triangle vertices & closing diagonal (4, 4) */
    CHECK(i82786_read8(&dev, 0x4000u + 2u * 32u + 2u) == 0x77u);
    CHECK(i82786_read8(&dev, 0x4000u + 2u * 32u + 6u) == 0x77u);
    CHECK(i82786_read8(&dev, 0x4000u + 6u * 32u + 6u) == 0x77u);
    CHECK(i82786_read8(&dev, 0x4000u + 4u * 32u + 4u) == 0x77u);

    /* Verify INCR_POINT path: (3,20) -> (3,21) -> (4,22) */
    CHECK(i82786_read8(&dev, 0x4000u + 20u * 32u + 3u) == 0x88u);
    CHECK(i82786_read8(&dev, 0x4000u + 21u * 32u + 3u) == 0x88u);
    CHECK(i82786_read8(&dev, 0x4000u + 22u * 32u + 4u) == 0x88u);
}

//-------------------------------------------------------------------------------------------------
// Function:    test_char_and_trap
// Description: Verify DEF_CHARSET_B, CHAR_O, CHAR_T, and Character Trap (GCTP).
// Parameter:   void                                    no parameter
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void test_char_and_trap(void)
{
    i82786_t dev;
    CHECK(i82786_init(&dev, g_vram, sizeof(g_vram), NULL) == 0);

    /* Byte-mode font base at 0x6000: 16-bit word offset table at base + code*2 (Manual 2-46) */
    i82786_write16(&dev, 0x6000u + 1u * 2u, 0x0100u); /* glyph #1 at 0x6000 + 0x0200 */
    i82786_write16(&dev, 0x6000u + 2u * 2u, 0x0110u); /* glyph #2 at 0x6000 + 0x0220 */

    /* Glyph #1: 3x2 (S=0, W-1=2, H-1=1 -> 0x0201), rows 101 / 010 */
    uint32_t g1 = 0x6000u + 0x0200u;
    i82786_write16(&dev, g1 + 0u, 0x0201u);
    i82786_write16(&dev, g1 + 2u, 0x0005u); /* 101b */
    i82786_write16(&dev, g1 + 4u, 0x0002u); /* 010b */

    /* Glyph #2: Trap bit T=1 (0x0080) */
    i82786_write16(&dev, 0x6000u + 0x0220u, 0x0281u);

    /* Byte string at 0x3200: [1, 2] */
    i82786_write16(&dev, 0x3200u, 0x0102u);

    uint32_t pc = 0x2000u;
    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_BITMAP << 8));
    emit16(&dev, &pc, 0x4000u); emit16(&dev, &pc, 0u);
    emit16(&dev, &pc, 15u);     emit16(&dev, &pc, 15u); emit16(&dev, &pc, 8u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_CHARSET_B << 8));
    emit16(&dev, &pc, 0x6000u); emit16(&dev, &pc, 0u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_DEF_COLORS << 8));
    emit16(&dev, &pc, 0xAAu); emit16(&dev, &pc, 0x11u);

    emit16(&dev, &pc, (uint16_t)(I82786_GP_OP_ABS_MOV << 8));
    emit16(&dev, &pc, 1u); emit16(&dev, &pc, 1u);

    emit16(&dev, &pc, (uint16_t)((I82786_GP_OP_CHAR_O << 8) | I82786_GP_GECL));
    emit16(&dev, &pc, 0x3200u); emit16(&dev, &pc, 0u); emit16(&dev, &pc, 2u);

    run_gp_list(&dev, 0x2000u);

    /* Glyph #1 drawn opaque at (1,1): row 0 = [AA, 11, AA], row 1 = [11, AA, 11] */
    CHECK(i82786_read8(&dev, 0x4000u + 1u * 16u + 1u) == 0xAAu);
    CHECK(i82786_read8(&dev, 0x4000u + 1u * 16u + 2u) == 0x11u);
    CHECK(i82786_read8(&dev, 0x4000u + 1u * 16u + 3u) == 0xAAu);
    CHECK(i82786_read8(&dev, 0x4000u + 2u * 16u + 2u) == 0xAAu);

    /* Glyph #2 must have triggered Character Trap (GCTP) and stopped with gp_cnt == 1 */
    CHECK((i82786_read16(&dev, I82786_REG_GP_STATUS) & I82786_GSTAT_GCTP) != 0);
    CHECK(dev.gp_cnt == 1u);
}

//-------------------------------------------------------------------------------------------------
// Function:    main
// Description: Run all Stage 4 unit tests.
// Parameter:   void                                    no parameter
// Return:      int                                     0 if all tests pass, 1 otherwise
//-------------------------------------------------------------------------------------------------
int main(void)
{
    test_circle_arc_poly_and_incr();
    test_char_and_trap();

    if (g_failures == 0) {
        printf("i82786 stage4 tests: ALL PASSED\n");
        return 0;
    }
    fprintf(stderr, "i82786 stage4 tests: %d FAILED\n", g_failures);
    return 1;
}
