//-------------------------------------------------------------------------------------------------
// File:        ym2151.h
//
// Description: Target-agnostic emulation of the Yamaha YM2151 (OPM) FM sound chip: 8 channels
//              with 4 operators each, 8 algorithms, feedback, envelope generator, LFO (AM/PM),
//              noise on channel 8, timers A/B with IRQ and stereo output. No host malloc is
//              used. The chip is clocked by rendering: every chip sample (clock / 64) advances
//              envelopes, LFO, noise and timers.
//
//              Bus interface as on the chip: A0 = 0 selects the address register, A0 = 1 the
//              data register; a read returns the status (bit 0 timer A, bit 1 timer B, bit 7
//              busy - always 0 here, writes take effect at once).
//
//              The arithmetic follows the documented OPM structure (log-sin/exp tables, 10-bit
//              envelope attenuation, key code/fraction pitch, DT1/DT2 detune) as described in
//              the YM2151 application manual and in public chip analyses; it is not bit-exact.
//              CSM mode (key-on by timer A) and the CT1/CT2 output pins are not emulated.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: operators, algorithms, EG, LFO, noise, timers, output   | ada
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_YM2151_H
#define Q9_YM2151_H

#include <stdint.h>

#define YM2151_CLOCK_DEFAULT  3579545u                 /* NTSC colour burst, as in X68000/arcade */

#define YM2151_STATUS_TIMER_A 0x01u
#define YM2151_STATUS_TIMER_B 0x02u
#define YM2151_STATUS_BUSY    0x80u

//-------------------------------------------------------------------------------------------------
// One operator (slot). Channel order of the four operators: M1, C1, M2, C2 (= OP1..OP4 of the
// algorithm diagrams); register order inside each 32-byte block is M1, M2, C1, C2.
//-------------------------------------------------------------------------------------------------
typedef struct {
    uint32_t phase;         /* 20-bit phase accumulator, 2^20 = one sine period                */
    uint32_t phase_step;    /* phase increment per chip sample (without LFO PM)                */
    uint16_t env_att;       /* envelope attenuation, 10 bits: 0 = loudest, 0x3FF = silent     */
    uint16_t sustain;       /* D1L as 10-bit attenuation                                      */
    uint16_t tl;            /* total level as 10-bit attenuation (TL << 3)                    */
    uint8_t  env_state;     /* YM2151_EG_ATTACK .. YM2151_EG_RELEASE                          */
    uint8_t  key_on;        /* 1 = keyed on                                                    */
    uint8_t  am_en;         /* AMS-EN: LFO amplitude modulation applies                        */
    uint8_t  rate[4];       /* effective 6-bit rates for attack, decay, sustain, release      */
} ym2151_op_t;

typedef struct {
    ym2151_op_t op[4];      /* M1, C1, M2, C2                                                   */
    int16_t     fb[2];      /* last two outputs of M1, for self-feedback                       */
} ym2151_ch_t;

typedef struct ym2151 {
    uint8_t     regs[256];
    uint8_t     addr;       /* last value written with A0 = 0                                   */
    uint8_t     status;     /* timer flags                                                      */
    uint32_t    clock;      /* master clock in Hz                                               */
    ym2151_ch_t ch[8];

    uint32_t    eg_counter; /* envelope counter, advances every 3 chip samples                 */
    uint8_t     eg_sub;     /* 0..2: chip samples since the last envelope tick                 */

    uint8_t     amd;        /* LFO AM depth (register 0x19, bit 7 = 0)                          */
    uint8_t     pmd;        /* LFO PM depth (register 0x19, bit 7 = 1)                          */
    uint32_t    lfo_counter;
    uint32_t    lfo_am;     /* current AM value after depth, 0..255                            */
    int32_t     lfo_pm;     /* current PM value after depth, -128..127                         */

    uint32_t    noise_lfsr;
    uint8_t     noise_count;

    uint8_t     timer_a_on; /* LOAD bits of register 0x14                                       */
    uint8_t     timer_b_on;
    uint32_t    timer_a_left; /* chip samples until overflow                                    */
    uint32_t    timer_b_left;

    /* linear resampler for ym2151_render (chip rate -> output rate) */
    uint32_t    rs_pos;     /* 16.16 position between rs_prev and rs_cur                        */
    uint32_t    rs_rate;    /* output rate the position refers to                              */
    int16_t     rs_prev[2];
    int16_t     rs_cur[2];
} ym2151_t;

enum { YM2151_EG_ATTACK = 0, YM2151_EG_DECAY = 1, YM2151_EG_SUSTAIN = 2, YM2151_EG_RELEASE = 3 };

//-------------------------------------------------------------------------------------------------
// API
//-------------------------------------------------------------------------------------------------
void     ym2151_init(ym2151_t *c, uint32_t clock_hz);           /* clock 0 = default           */
void     ym2151_reset(ym2151_t *c);                             /* all registers 0, silent      */
void     ym2151_write(ym2151_t *c, unsigned a0, uint8_t val);   /* a0: 0 address, 1 data        */
uint8_t  ym2151_read(const ym2151_t *c, unsigned a0);           /* status, both addresses       */
void     ym2151_write_reg(ym2151_t *c, uint8_t reg, uint8_t val); /* address + data in one go   */
int      ym2151_irq_pending(const ym2151_t *c);                 /* 1 = a timer flag is set      */
uint32_t ym2151_sample_rate(const ym2151_t *c);                 /* chip rate, clock / 64        */

/* Generate 'frames' stereo frames (L/R interleaved) at the chip rate. */
void     ym2151_generate(ym2151_t *c, int16_t *lr, uint32_t frames);

/* Generate 'frames' stereo frames at 'out_rate' Hz (linear interpolation from the chip rate). */
void     ym2151_render(ym2151_t *c, int16_t *lr, uint32_t frames, uint32_t out_rate);

/* Key code of a MIDI note for registers 0x28+ch (MIDI 69 = A4 = 0x4A); -1 outside the range. */
int      ym2151_midi_to_kc(int midi_note);

#endif /* Q9_YM2151_H */
