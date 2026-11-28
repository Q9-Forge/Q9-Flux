//-------------------------------------------------------------------------------------------------
// File:        lmc1992.h
//
// Description: Tone and volume control in the style of the National Semiconductor LMC1992
//              (Atari STE): master volume -80..0 dB, left and right volume -40..0 dB, bass and
//              treble -12..+12 dB, all in 2 dB steps, plus the input selection. The chip itself
//              is analog; here it works on the summed digital signal of the host mixer.
//
//              Register interface (one byte each, our own instead of the STE's serial
//              MICROWIRE): 0 master (0..40, 40 = 0 dB), 1 left (0..20, 20 = 0 dB), 2 right,
//              3 bass (0..12, 6 = flat), 4 treble, 5 input selection (bit mask of the sources
//              that go into the sum: bit 0 YM2151, bit 1 VS1053b, bit 2 sample chip, ...).
//              Values out of range are clamped. Reset: everything 0 dB/flat, all sources on.
//
//              Filters: first-order shelving, bass around 150 Hz, treble around 6 kHz (one-pole
//              low-pass, boost/cut = (gain - 1) x low-pass part resp. high-pass part).
//              No libm: gains are powers of 10^(2/20) by repeated multiplication.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: volumes, bass, treble, input selection                  | ada
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_LMC1992_H
#define Q9_LMC1992_H

#include <stdint.h>

enum { LMC1992_MASTER = 0, LMC1992_LEFT, LMC1992_RIGHT, LMC1992_BASS, LMC1992_TREBLE,
       LMC1992_INPUT, LMC1992_NREGS };

#define LMC1992_MASTER_MAX 40u      /* 0 dB; 0 = -80 dB                                         */
#define LMC1992_LR_MAX     20u      /* 0 dB; 0 = -40 dB                                         */
#define LMC1992_TONE_MAX   12u      /* +12 dB; 0 = -12 dB                                       */
#define LMC1992_TONE_FLAT  6u
#define LMC1992_INPUT_ALL  0xFFu

typedef struct {
    uint8_t reg[LMC1992_NREGS];
    float   gain[2];                /* master x left / right                                    */
    float   bass_k;                 /* bass gain - 1                                            */
    float   treble_k;               /* treble gain - 1                                          */
    float   lp_bass[2];             /* filter states per channel                                */
    float   lp_treble[2];
} lmc1992_t;

void    lmc1992_init(lmc1992_t *t);
void    lmc1992_write(lmc1992_t *t, unsigned reg, uint8_t val);
uint8_t lmc1992_read(const lmc1992_t *t, unsigned reg);

/* Apply tone and volume in place to 'frames' stereo frames at 'rate' Hz. */
void    lmc1992_process(lmc1992_t *t, int16_t *lr, uint32_t frames, uint32_t rate);

#endif /* Q9_LMC1992_H */
