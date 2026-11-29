//-------------------------------------------------------------------------------------------------
// File:        lmc1992.c
//
// Description: Tone and volume control (LMC1992 style), see lmc1992.h.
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

#include "lmc1992.h"
#include <string.h>

#define STEP_2DB    1.2589254f  /* 10^(2/20)                                                */
#define BASS_HZ     150.0f
#define TREBLE_HZ   6000.0f
#define TWO_PI      6.2831853f

/* 10^(2 * steps / 20) for steps -40..+40, by repeated multiplication. */
static float db2_gain(int steps)
{
    float g = 1.0f;
    int   i;
    for (i = 0; i < (steps < 0 ? -steps : steps); i++)
        g *= STEP_2DB;
    return steps < 0 ? 1.0f / g : g;
}

static void update(lmc1992_t *t)
{
    float master = db2_gain((int)t->reg[LMC1992_MASTER] - (int)LMC1992_MASTER_MAX);
    t->gain[0]  = master * db2_gain((int)t->reg[LMC1992_LEFT] - (int)LMC1992_LR_MAX);
    t->gain[1]  = master * db2_gain((int)t->reg[LMC1992_RIGHT] - (int)LMC1992_LR_MAX);
    t->bass_k   = db2_gain((int)t->reg[LMC1992_BASS] - (int)LMC1992_TONE_FLAT) - 1.0f;
    t->treble_k = db2_gain((int)t->reg[LMC1992_TREBLE] - (int)LMC1992_TONE_FLAT) - 1.0f;
}

void lmc1992_init(lmc1992_t *t)
{
    memset(t, 0, sizeof(*t));
    t->reg[LMC1992_MASTER] = LMC1992_MASTER_MAX;
    t->reg[LMC1992_LEFT]   = LMC1992_LR_MAX;
    t->reg[LMC1992_RIGHT]  = LMC1992_LR_MAX;
    t->reg[LMC1992_BASS]   = LMC1992_TONE_FLAT;
    t->reg[LMC1992_TREBLE] = LMC1992_TONE_FLAT;
    t->reg[LMC1992_INPUT]  = LMC1992_INPUT_ALL;
    update(t);
}

void lmc1992_write(lmc1992_t *t, unsigned reg, uint8_t val)
{
    static const uint8_t max[LMC1992_NREGS] = {
        LMC1992_MASTER_MAX, LMC1992_LR_MAX, LMC1992_LR_MAX, LMC1992_TONE_MAX, LMC1992_TONE_MAX,
        0xFFu
    };
    if (reg >= LMC1992_NREGS)
        return;
    t->reg[reg] = val > max[reg] ? max[reg] : val;
    update(t);
}

uint8_t lmc1992_read(const lmc1992_t *t, unsigned reg)
{
    return reg < LMC1992_NREGS ? t->reg[reg] : 0;
}

void lmc1992_process(lmc1992_t *t, int16_t *lr, uint32_t frames, uint32_t rate)
{
    float    wb = TWO_PI * BASS_HZ / (float)rate;  /* one-pole low-pass: a = w / (1 + w)   */
    float    wt = TWO_PI * TREBLE_HZ / (float)rate;
    float    ab = wb / (1.0f + wb);
    float    at = wt / (1.0f + wt);
    int      flat = t->bass_k == 0.0f && t->treble_k == 0.0f;
    uint32_t i;
    int      c;

    if (rate == 0)
        return;
    for (i = 0; i < frames; i++) {
        for (c = 0; c < 2; c++) {
            float x = (float)lr[i * 2u + (uint32_t)c];
            float y = x;
            /* filter states always run, so that switching tone on does not click */
            t->lp_bass[c] += ab * (x - t->lp_bass[c]);
            if (!flat) {
                y = x + t->bass_k * t->lp_bass[c];
            }
            t->lp_treble[c] += at * (y - t->lp_treble[c]);
            if (!flat)
                y = y + t->treble_k * (y - t->lp_treble[c]);
            y *= t->gain[c];
            if (y > 32767.0f)
                y = 32767.0f;
            else if (y < -32768.0f)
                y = -32768.0f;
            lr[i * 2u + (uint32_t)c] = (int16_t)y;
        }
    }
}
