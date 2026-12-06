//-------------------------------------------------------------------------------------------------
// File:         22_test_fpu_fmovem.c
//
// Description:  Host test of FMOVEM in the Musashi FPU (68030 with coprocessor), without a Q9
//               board or OS. Covers the FPU context switch of the Q9-System kernel (data and
//               control registers to and from (d16,An)), the memory order of the M68000 PRM
//               (FP0 and FPCR at the lowest address), predecrement/postincrement lists and
//               dynamic lists. Before the fix a multi-register FMOVEM evaluated its <ea> once
//               per register and read the following instruction words as displacements.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-06| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
#include "m68kcpu.h"

#define RAM_SIZE        65536u
#define VEC_SSP         0x0000u     // reset vector: initial supervisor stack pointer
#define VEC_PC          0x0004u     // reset vector: initial program counter
#define VEC_LINE_F      0x002Cu     // vector 11: unimplemented F-line opcode
#define INITIAL_SSP     0x8000u
#define CODE            0x0100u     // test code
#define LINE_F_HANDLER  0x0400u     // STOP #SR_LINE_F: marks an unexpected F-line trap
#define SAVE_AREA       0x2000u     // FPU save area (A1 in the context switch case)
#define SAVE_FP_OFS     0x0008u     // FP0-FP7 in the save area
#define SAVE_CTL_OFS    0x0068u     // FPCR/FPSR/FPIAR in the save area
#define FP_EXT_SIZE     12u         // bytes of one extended precision register in memory
#define OP_STOP         0x4E72u
#define OP_NOP          0x4E71u
#define SR_DONE         0x2700u     // STOP operand at the regular end of the test code
#define SR_LINE_F       0x2701u     // STOP operand in the F-line handler

static uint8_t ram[RAM_SIZE];
static unsigned accesses_outside_ram;

unsigned int m68k_read_memory_8(unsigned int a) {
    if (a >= RAM_SIZE) { accesses_outside_ram++; return 0; }
    return ram[a];
}
unsigned int m68k_read_memory_16(unsigned int a) {
    return (m68k_read_memory_8(a) << 8) | m68k_read_memory_8(a + 1);
}
unsigned int m68k_read_memory_32(unsigned int a) {
    return (m68k_read_memory_16(a) << 16) | m68k_read_memory_16(a + 2);
}
void m68k_write_memory_8(unsigned int a, unsigned int v) {
    if (a >= RAM_SIZE) { accesses_outside_ram++; return; }
    ram[a] = (uint8_t)v;
}
void m68k_write_memory_16(unsigned int a, unsigned int v) {
    m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v);
}
void m68k_write_memory_32(unsigned int a, unsigned int v) {
    m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v);
}
void m68k_write_memory_32_pd(unsigned int a, unsigned int v) {
    m68k_write_memory_32(a, v);
}

//-------------------------------------------------------------------------------------------------
// Function:     put16
// Description:  Store a big-endian word in the test RAM.
// Parameter:    unsigned a                       address
//               unsigned v                       value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void put16(unsigned a, unsigned v) { m68k_write_memory_16(a, v); }

//-------------------------------------------------------------------------------------------------
// Function:     put32
// Description:  Store a big-endian long word in the test RAM.
// Parameter:    unsigned a                       address
//               unsigned v                       value
// Return:       void
//-------------------------------------------------------------------------------------------------
static void put32(unsigned a, unsigned v) { m68k_write_memory_32(a, v); }

//-------------------------------------------------------------------------------------------------
// Function:     fp_pattern
// Description:  Distinct extended precision test value for FP register n.
// Parameter:    int n                            register number 0..7
//               int variant                      0 or 1, gives a second set of values
// Return:       floatx80                         test value
//-------------------------------------------------------------------------------------------------
static floatx80 fp_pattern(int n, int variant) {
    floatx80 v;
    v.high = (uint16)(0x3FF0u + (unsigned)n + (variant ? 0x10u : 0u));
    v.low = 0x8000000000000000ULL | ((uint64)(n + 1) << 40) | (variant ? 0x5555ULL : 0xAAAAULL);
    return v;
}

//-------------------------------------------------------------------------------------------------
// Function:     mem_is_fp
// Description:  Check that memory holds an FP register value in the 96-bit memory format
//               (exponent word, zero word, 64-bit mantissa).
// Parameter:    unsigned a                       address
//               floatx80 v                       expected value
// Return:       int                              1 on match
//-------------------------------------------------------------------------------------------------
static int mem_is_fp(unsigned a, floatx80 v) {
    return m68k_read_memory_32(a) == ((uint32)v.high << 16) &&
           m68k_read_memory_32(a + 4) == (uint32)(v.low >> 32) &&
           m68k_read_memory_32(a + 8) == (uint32)v.low;
}

//-------------------------------------------------------------------------------------------------
// Function:     fp_equal
// Description:  Compare two extended precision values bit for bit.
// Parameter:    floatx80 a, floatx80 b           values
// Return:       int                              1 if equal
//-------------------------------------------------------------------------------------------------
static int fp_equal(floatx80 a, floatx80 b) {
    return a.high == b.high && a.low == b.low;
}

//-------------------------------------------------------------------------------------------------
// Function:     start
// Description:  Prepare RAM with reset vectors, the F-line handler and a cleared save area,
//               reset the CPU. The caller places the test code at CODE and ends it with
//               end_code().
// Parameter:    void
// Return:       void
//-------------------------------------------------------------------------------------------------
static void start(void) {
    memset(ram, 0, sizeof ram);
    put32(VEC_SSP, INITIAL_SSP); put32(VEC_PC, CODE); put32(VEC_LINE_F, LINE_F_HANDLER);
    put16(LINE_F_HANDLER, OP_STOP); put16(LINE_F_HANDLER + 2, SR_LINE_F);
    accesses_outside_ram = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     run_to
// Description:  Reset, apply the register setup and run until the CPU stops; check that it
//               stopped at the regular end (STOP at end_pc) and not in the F-line handler.
// Parameter:    unsigned end_pc                  address of the final STOP instruction
//               const char *what                 test name for messages
// Return:       int                              0 on success
//-------------------------------------------------------------------------------------------------
static int run_to(unsigned end_pc, const char *what) {
    m68k_execute(10000);
    if (!m68k_is_stopped() || m68k_get_reg(NULL, M68K_REG_PC) != end_pc + 4u || accesses_outside_ram) {
        fprintf(stderr, "FAIL %s: stopped=%d PC=%08x (expected %08x) outside=%u\n", what,
                m68k_is_stopped(), m68k_get_reg(NULL, M68K_REG_PC), end_pc + 4u, accesses_outside_ram);
        return 1;
    }
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     check_context_switch
// Description:  The kernel's FPU context switch: FMOVEM.X FP0-FP7,(d16,A1), FMOVEM.L
//               FPCR/FPSR/FPIAR,(d16,A1), then the reverse. Checks layout, the instruction
//               stream after the FMOVEMs and that nothing outside the save area is written.
// Parameter:    void
// Return:       int                              0 on success
//-------------------------------------------------------------------------------------------------
static int check_context_switch(void) {
    unsigned pc = CODE, a;
    int i;

    start();
    put16(pc, 0xF229); put16(pc + 2, 0xF0FF); put16(pc + 4, SAVE_FP_OFS); pc += 6;   // FMOVEM.X FP0-FP7,d16(A1)
    put16(pc, 0xF229); put16(pc + 2, 0xBC00); put16(pc + 4, SAVE_CTL_OFS); pc += 6;  // FMOVEM.L FPCR/FPSR/FPIAR,d16(A1)
    put16(pc, OP_NOP); pc += 2;
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_A1, SAVE_AREA);
    for (i = 0; i < 8; i++) REG_FP[i] = fp_pattern(i, 0);
    REG_FPCR = 0x00000010u; REG_FPSR = 0x08000000u; REG_FPIAR = 0x12345678u;
    if (run_to(pc, "context save")) return 1;
    for (i = 0; i < 8; i++) {
        if (!mem_is_fp(SAVE_AREA + SAVE_FP_OFS + (unsigned)i * FP_EXT_SIZE, fp_pattern(i, 0))) {
            fprintf(stderr, "FAIL context save: FP%d not at save area +%u\n", i,
                    SAVE_FP_OFS + (unsigned)i * FP_EXT_SIZE);
            return 1;
        }
    }
    if (m68k_read_memory_32(SAVE_AREA + SAVE_CTL_OFS) != 0x00000010u ||
        m68k_read_memory_32(SAVE_AREA + SAVE_CTL_OFS + 4) != 0x08000000u ||
        m68k_read_memory_32(SAVE_AREA + SAVE_CTL_OFS + 8) != 0x12345678u) {
        fputs("FAIL context save: FPCR/FPSR/FPIAR layout\n", stderr);
        return 1;
    }
    for (a = 0; a < RAM_SIZE; a++) {
        int in_save = a >= SAVE_AREA + SAVE_FP_OFS && a < SAVE_AREA + SAVE_CTL_OFS + 12u;
        int in_setup = a < 8u || (a >= VEC_LINE_F && a < VEC_LINE_F + 4u) ||
                       (a >= CODE && a < pc + 4u) || (a >= LINE_F_HANDLER && a < LINE_F_HANDLER + 4u);
        if (!in_save && !in_setup && ram[a] != 0) {
            fprintf(stderr, "FAIL context save: stray write at %04x\n", a);
            return 1;
        }
    }
    puts("PASS FMOVEM FP0-FP7 and FPCR/FPSR/FPIAR to (d16,An): layout, no stray writes, PC");

    // Restore into cleared registers from the same save area.
    pc = CODE;
    put16(pc, 0xF229); put16(pc + 2, 0x9C00); put16(pc + 4, SAVE_CTL_OFS); pc += 6;  // FMOVEM.L d16(A1),FPCR/FPSR/FPIAR
    put16(pc, 0xF229); put16(pc + 2, 0xD0FF); put16(pc + 4, SAVE_FP_OFS); pc += 6;   // FMOVEM.X d16(A1),FP0-FP7
    put16(pc, OP_NOP); pc += 2;
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_A1, SAVE_AREA);
    for (i = 0; i < 8; i++) REG_FP[i] = fp_pattern(i, 1);
    REG_FPCR = 0; REG_FPSR = 0; REG_FPIAR = 0;
    if (run_to(pc, "context restore")) return 1;
    for (i = 0; i < 8; i++) {
        if (!fp_equal(REG_FP[i], fp_pattern(i, 0))) {
            fprintf(stderr, "FAIL context restore: FP%d\n", i);
            return 1;
        }
    }
    if (REG_FPCR != 0x00000010u || REG_FPSR != 0x08000000u || REG_FPIAR != 0x12345678u) {
        fputs("FAIL context restore: FPCR/FPSR/FPIAR\n", stderr);
        return 1;
    }
    puts("PASS FMOVEM (d16,An) to FPCR/FPSR/FPIAR and FP0-FP7 restores the context");
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     check_predec_postinc
// Description:  FMOVEM.X FP0/FP2/FP5,-(A7) (predecrement list: bit n = FPn) and
//               FMOVEM.X (A7)+,FP0/FP2/FP5 (control list: bit 7-n = FPn). FP0 lies at the
//               lowest address, A7 moves by the whole list.
// Parameter:    void
// Return:       int                              0 on success
//-------------------------------------------------------------------------------------------------
static int check_predec_postinc(void) {
    unsigned pc = CODE, sp;
    int i;

    start();
    put16(pc, 0xF227); put16(pc + 2, 0xE025); pc += 4;   // FMOVEM.X FP0/FP2/FP5,-(A7)
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    for (i = 0; i < 8; i++) REG_FP[i] = fp_pattern(i, 0);
    if (run_to(pc, "predecrement")) return 1;
    sp = m68k_get_reg(NULL, M68K_REG_A7);
    if (sp != INITIAL_SSP - 3u * FP_EXT_SIZE || !mem_is_fp(sp, fp_pattern(0, 0)) ||
        !mem_is_fp(sp + FP_EXT_SIZE, fp_pattern(2, 0)) || !mem_is_fp(sp + 2u * FP_EXT_SIZE, fp_pattern(5, 0))) {
        fprintf(stderr, "FAIL predecrement: A7=%08x or order of FP0/FP2/FP5\n", sp);
        return 1;
    }
    puts("PASS FMOVEM.X FP0/FP2/FP5,-(A7): FP0 at the lowest address");

    pc = CODE;
    put16(pc, 0xF21F); put16(pc + 2, 0xD0A4); pc += 4;   // FMOVEM.X (A7)+,FP0/FP2/FP5
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_A7, sp);
    for (i = 0; i < 8; i++) REG_FP[i] = fp_pattern(i, 1);
    if (run_to(pc, "postincrement")) return 1;
    if (m68k_get_reg(NULL, M68K_REG_A7) != INITIAL_SSP) {
        fputs("FAIL postincrement: A7 not advanced by the list\n", stderr);
        return 1;
    }
    for (i = 0; i < 8; i++) {
        int loaded = i == 0 || i == 2 || i == 5;
        if (!fp_equal(REG_FP[i], fp_pattern(i, loaded ? 0 : 1))) {
            fprintf(stderr, "FAIL postincrement: FP%d\n", i);
            return 1;
        }
    }
    puts("PASS FMOVEM.X (A7)+,FP0/FP2/FP5 loads the same registers back");
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     check_dynamic_list
// Description:  FMOVEM.X D0,(A1) with D0 = FP0|FP7 in control list order.
// Parameter:    void
// Return:       int                              0 on success
//-------------------------------------------------------------------------------------------------
static int check_dynamic_list(void) {
    unsigned pc = CODE;
    int i;

    start();
    put16(pc, 0xF211); put16(pc + 2, 0xF800); pc += 4;   // FMOVEM.X D0,(A1)
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    m68k_set_reg(M68K_REG_A1, SAVE_AREA);
    m68k_set_reg(M68K_REG_D0, 0x81);                     // bit 7 = FP0, bit 0 = FP7
    for (i = 0; i < 8; i++) REG_FP[i] = fp_pattern(i, 0);
    if (run_to(pc, "dynamic list")) return 1;
    if (!mem_is_fp(SAVE_AREA, fp_pattern(0, 0)) || !mem_is_fp(SAVE_AREA + FP_EXT_SIZE, fp_pattern(7, 0)) ||
        m68k_get_reg(NULL, M68K_REG_A1) != SAVE_AREA) {
        fputs("FAIL dynamic list FMOVEM.X D0,(A1)\n", stderr);
        return 1;
    }
    puts("PASS FMOVEM.X D0,(A1): dynamic list, (An) advances through memory");
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     check_control_immediate
// Description:  FMOVEM.L #imm,#imm,FPCR/FPSR keeps reading its immediates one after the other.
// Parameter:    void
// Return:       int                              0 on success
//-------------------------------------------------------------------------------------------------
static int check_control_immediate(void) {
    unsigned pc = CODE;

    start();
    put16(pc, 0xF23C); put16(pc + 2, 0x9800);            // FMOVEM.L #,#,FPCR/FPSR
    put32(pc + 4, 0x00000020u); put32(pc + 8, 0x00000800u); pc += 12;
    put16(pc, OP_STOP); put16(pc + 2, SR_DONE);
    m68k_pulse_reset();
    if (run_to(pc, "control immediate")) return 1;
    if (REG_FPCR != 0x00000020u || REG_FPSR != 0x00000800u) {
        fputs("FAIL FMOVEM.L #,#,FPCR/FPSR\n", stderr);
        return 1;
    }
    puts("PASS FMOVEM.L #,#,FPCR/FPSR");
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:     main
// Description:  Run all FMOVEM checks on a 68030.
// Parameter:    void
// Return:       int                              0 if all checks pass
//-------------------------------------------------------------------------------------------------
int main(void) {
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68030);
    if (check_context_switch() || check_predec_postinc() || check_dynamic_list() ||
        check_control_immediate()) {
        return 1;
    }
    puts("ALL FMOVEM CHECKS PASSED");
    return 0;
}
