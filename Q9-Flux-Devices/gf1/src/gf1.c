//-------------------------------------------------------------------------------------------------
// File:        gf1.c
//
// Description: Gravis UltraSound GF1 core, see gf1.h.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: voices, DRAM, volume/ramps, pan, timers, IRQ            | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "gf1.h"
#include <string.h>

#define DRAM_MASK (GF1_DRAM_SIZE - 1u)

/* voice control / ramp control bits */
#define VC_STOPPED 0x01u
#define VC_STOP    0x02u
#define VC_LOOP    0x08u
#define VC_BIDIR   0x10u
#define VC_IRQ     0x20u
#define VC_DEC     0x40u
#define VC_PEND    0x80u

static double addr_of(uint16_t hi, uint16_t lo)        /* 20.9 -> samples                  */
{
    uint32_t v = ((uint32_t)(hi & 0x1FFFu) << 16) | lo;
    return (double)v / 512.0;
}

static void pos_split(double pos, uint16_t *hi, uint16_t *lo)
{
    uint32_t v = (uint32_t)(pos * 512.0) & 0x1FFFFFFFu;
    *hi = (uint16_t)(v >> 16);
    *lo = (uint16_t)v;
}

/* 16-bit data registers (write numbers; reads are +0x80) */
static int is16(unsigned reg)
{
    switch (reg & 0x7Fu) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05:
    case 0x09: case 0x0A: case 0x0B: case 0x42: case 0x43:
        return 1;
    default:
        return 0;
    }
}

static void update_irq(gf1_t *g)
{
    int i;
    uint8_t wave = 0, ramp = 0;
    for (i = 0; i < GF1_VOICES; i++) {
        if (g->v[i].ctrl & VC_PEND)
            wave = GF1_IRQ_WAVE;
        if (g->v[i].ramp_ctrl & VC_PEND)
            ramp = GF1_IRQ_RAMP;
    }
    g->irq_status = (uint8_t)((g->irq_status & (GF1_IRQ_T1 | GF1_IRQ_T2)) | wave | ramp);
}

void gf1_reset(gf1_t *g)
{
    int i;
    memset(g->v, 0, sizeof(g->v));
    for (i = 0; i < GF1_VOICES; i++) {
        g->v[i].ctrl      = VC_STOPPED | VC_STOP;
        g->v[i].ramp_ctrl = VC_STOPPED | VC_STOP;
        g->v[i].pan       = 7;
    }
    g->voice_sel = g->reg_sel = g->data_lo = 0;
    g->active     = 14;
    g->dram_addr  = 0;
    g->timer_ctl  = 0;
    g->t1_count   = g->t2_count = 0;
    g->tsel       = 0;
    g->timer_run  = 0;
    g->timer_mask = 0;
    g->adlib_flags = 0;
    g->t1_us = g->t2_us = 0.0;
    g->irq_status = 0;
    memset(g->other, 0, sizeof(g->other));
}

void gf1_init(gf1_t *g)
{
    memset(g->dram, 0, sizeof(g->dram));
    g->mix_ctrl = 0;
    g->reset    = 0x07;          /* running, DAC on, IRQ on: the driver need not toggle it   */
    gf1_reset(g);
}

uint32_t gf1_mix_rate(const gf1_t *g)
{
    return 617400u / g->active;
}

//-------------------------------------------------------------------------------------------------
// Register access
//-------------------------------------------------------------------------------------------------
static void reg_write(gf1_t *g, unsigned reg, uint16_t val)
{
    gf1_voice_t *v = &g->v[g->voice_sel & 31u];

    switch (reg) {
    case 0x00:
        v->ctrl = (uint8_t)((v->ctrl & VC_PEND) | (val & 0x7Fu));
        if (!(val & (VC_STOPPED | VC_STOP)))
            v->ctrl &= (uint8_t)~(VC_STOPPED | VC_STOP);
        if (!(v->ctrl & VC_IRQ))
            v->ctrl &= (uint8_t)~VC_PEND;
        break;
    case 0x01: v->fc = val; break;
    case 0x02: v->start_hi = val & 0x1FFFu; break;
    case 0x03: v->start_lo = val & 0xFFE0u; break;  /* start/end: 4 fraction bits         */
    case 0x04: v->end_hi = val & 0x1FFFu; break;
    case 0x05: v->end_lo = val & 0xFFE0u; break;
    case 0x06: v->ramp_rate = (uint8_t)val; break;
    case 0x07: v->ramp_start = (uint8_t)val; break;
    case 0x08: v->ramp_end = (uint8_t)val; break;
    case 0x09: v->vol = val & 0xFFF0u; break;
    case 0x0A: {
        uint16_t hi, lo;
        pos_split(v->pos, &hi, &lo);
        v->pos = addr_of(val, lo);
        break;
    }
    case 0x0B: {
        uint16_t hi, lo;
        pos_split(v->pos, &hi, &lo);
        v->pos = addr_of(hi, val);
        break;
    }
    case 0x0C: v->pan = (uint8_t)(val & 15u); break;
    case 0x0D:
        v->ramp_ctrl = (uint8_t)((v->ramp_ctrl & VC_PEND) | (val & 0x7Fu));
        if (!(val & (VC_STOPPED | VC_STOP)))
            v->ramp_ctrl &= (uint8_t)~(VC_STOPPED | VC_STOP);
        if (!(v->ramp_ctrl & VC_IRQ))
            v->ramp_ctrl &= (uint8_t)~VC_PEND;
        break;
    case 0x0E: {
        unsigned n = (val & 31u) + 1u;
        g->active = (uint8_t)(n < 14u ? 14u : n);
        break;
    }
    case 0x43: g->dram_addr = (g->dram_addr & 0xF0000u) | val; break;
    case 0x44: g->dram_addr = (g->dram_addr & 0x0FFFFu) | ((uint32_t)(val & 15u) << 16); break;
    case 0x45:
        if (!(val & GF1_IRQ_T1))
            g->irq_status &= (uint8_t)~GF1_IRQ_T1;  /* bit off acknowledges the timer IRQ   */
        if (!(val & GF1_IRQ_T2))
            g->irq_status &= (uint8_t)~GF1_IRQ_T2;
        g->timer_ctl = (uint8_t)val;
        break;
    case 0x46: g->t1_count = (uint8_t)val; break;
    case 0x47: g->t2_count = (uint8_t)val; break;
    case 0x4C:
        if (!(val & 1u))
            gf1_reset(g);
        g->reset = (uint8_t)val;
        break;
    default:
        if (reg >= 0x41 && reg <= 0x4F)
            g->other[reg - 0x41u] = (uint8_t)val;
        break;
    }
    update_irq(g);
}

static uint16_t reg_read(gf1_t *g, unsigned reg)
{
    gf1_voice_t *v = &g->v[g->voice_sel & 31u];
    uint16_t     hi, lo;

    switch (reg) {
    case 0x80: return v->ctrl;
    case 0x81: return v->fc;
    case 0x82: return v->start_hi;
    case 0x83: return v->start_lo;
    case 0x84: return v->end_hi;
    case 0x85: return v->end_lo;
    case 0x86: return v->ramp_rate;
    case 0x87: return v->ramp_start;
    case 0x88: return v->ramp_end;
    case 0x89: return v->vol;
    case 0x8A: pos_split(v->pos, &hi, &lo); return hi;
    case 0x8B: pos_split(v->pos, &hi, &lo); return lo;
    case 0x8C: return v->pan;
    case 0x8D: return v->ramp_ctrl;
    case 0x8E: return (uint16_t)(0xC0u | (g->active - 1u));
    case 0x8F: {                             /* first voice with a pending IRQ, then clear */
        int i;
        for (i = 0; i < GF1_VOICES; i++) {
            uint8_t r = 0xE0u | (uint8_t)i;
            if (g->v[i].ctrl & VC_PEND)
                r &= (uint8_t)~0x80u;        /* active low: wave table IRQ                */
            if (g->v[i].ramp_ctrl & VC_PEND)
                r &= (uint8_t)~0x40u;        /* active low: volume ramp IRQ               */
            if (r != (0xE0u | (uint8_t)i)) {
                g->v[i].ctrl &= (uint8_t)~VC_PEND;
                g->v[i].ramp_ctrl &= (uint8_t)~VC_PEND;
                update_irq(g);
                return r;
            }
        }
        return 0xE0u;
    }
    case 0x43: return (uint16_t)g->dram_addr;
    case 0x44: return (uint16_t)(g->dram_addr >> 16);
    case 0x45: return g->timer_ctl;
    case 0x46: return g->t1_count;
    case 0x47: return g->t2_count;
    case 0x4C: return g->reset;
    default:
        if (reg >= 0x41 && reg <= 0x4F)
            return g->other[reg - 0x41u];
        return 0;
    }
}

uint8_t gf1_read(gf1_t *g, unsigned port)
{
    switch (port & 0x1Fu) {
    case GF1_P_MIX:     return g->mix_ctrl;
    case GF1_P_IRQSTAT: return g->irq_status;
    case GF1_P_TSEL:    return (uint8_t)(g->adlib_flags | (g->adlib_flags ? 0x80u : 0u));
    case GF1_P_VOICE:   return g->voice_sel;
    case GF1_P_REG:     return g->reg_sel;
    case GF1_P_DATALO:  return (uint8_t)reg_read(g, g->reg_sel);
    case GF1_P_DATAHI: {
        uint16_t v = reg_read(g, g->reg_sel);
        return (uint8_t)(is16(g->reg_sel) ? v >> 8 : v);
    }
    case GF1_P_DRAM:    return g->dram[g->dram_addr & DRAM_MASK];
    default:            return 0xFFu;
    }
}

void gf1_write(gf1_t *g, unsigned port, uint8_t val)
{
    switch (port & 0x1Fu) {
    case GF1_P_MIX:
        g->mix_ctrl = val;
        break;
    case GF1_P_TSEL:
        g->tsel = val;
        break;
    case GF1_P_TDATA:
        if (g->tsel != 4)
            break;
        if (val & 0x80u) {                   /* reset the AdLib timer flags               */
            g->adlib_flags = 0;
            break;
        }
        g->timer_mask = val & 0x60u;
        if ((val & 1u) && !(g->timer_run & 1u))
            g->t1_us = 0.0;
        if ((val & 2u) && !(g->timer_run & 2u))
            g->t2_us = 0.0;
        g->timer_run = val & 3u;
        break;
    case GF1_P_VOICE:
        g->voice_sel = val & 31u;
        break;
    case GF1_P_REG:
        g->reg_sel = val;
        break;
    case GF1_P_DATALO:
        g->data_lo = val;
        break;
    case GF1_P_DATAHI:
        if (g->reg_sel < 0x80)
            reg_write(g, g->reg_sel, is16(g->reg_sel) ? (uint16_t)((val << 8) | g->data_lo) : val);
        break;
    case GF1_P_DRAM:
        g->dram[g->dram_addr & DRAM_MASK] = val;
        break;
    default:
        break;
    }
}

int gf1_irq_pending(const gf1_t *g)
{
    return (g->reset & 0x04u) && (g->irq_status & (GF1_IRQ_T1 | GF1_IRQ_T2 | GF1_IRQ_WAVE |
                                                   GF1_IRQ_RAMP)) != 0;
}

//-------------------------------------------------------------------------------------------------
// Playback
//-------------------------------------------------------------------------------------------------
/* 12-bit log volume -> linear gain: (256 + m) * 2^e / 2^24 */
static double vol_gain(uint16_t vol)
{
    unsigned v = vol >> 4;
    unsigned e = v >> 8;
    unsigned m = v & 0xFFu;
    if (v < 0x100u)
        return 0.0;
    return (double)((256u + m) << e) / 16777216.0;
}

/* After a step: handle the loop end (forward) or loop start (backward): wrap, turn or stop. */
static void voice_bounds(gf1_voice_t *v)
{
    double start = addr_of(v->start_hi, v->start_lo);
    double end   = addr_of(v->end_hi, v->end_lo);
    double len   = end - start;

    if (!(v->ctrl & VC_DEC)) {
        if (v->pos < end)
            return;
        if (v->ctrl & VC_IRQ)
            v->ctrl |= VC_PEND;
        if (!(v->ctrl & VC_LOOP) || len <= 0.0) {
            v->ctrl |= VC_STOPPED;
            v->pos = end;
        } else if (v->ctrl & VC_BIDIR) {
            v->ctrl |= VC_DEC;
            v->pos = end - (v->pos - end);
        } else {
            while (v->pos >= end)
                v->pos -= len;
        }
    } else {
        if (v->pos > start)
            return;
        if (v->ctrl & VC_IRQ)
            v->ctrl |= VC_PEND;
        if (!(v->ctrl & VC_LOOP) || len <= 0.0) {
            v->ctrl |= VC_STOPPED;
            v->pos = start;
        } else if (v->ctrl & VC_BIDIR) {
            v->ctrl &= (uint8_t)~VC_DEC;
            v->pos = start + (start - v->pos);
        } else {
            while (v->pos <= start)
                v->pos += len;
        }
    }
}

static void voice_ramp(gf1_voice_t *v, double chip_samples)
{
    static const unsigned period[4] = { 1u, 8u, 64u, 512u };
    unsigned per = period[v->ramp_rate >> 6];
    unsigned inc = v->ramp_rate & 0x3Fu;

    if (v->ramp_ctrl & VC_STOPPED)
        return;
    v->ramp_acc += chip_samples;
    while (v->ramp_acc >= per) {
        int vol = v->vol >> 4;
        int lo  = v->ramp_start << 4;
        int hi  = v->ramp_end << 4;
        v->ramp_acc -= per;
        if (inc == 0)
            break;
        vol += (v->ramp_ctrl & VC_DEC) ? -(int)inc : (int)inc;
        if (vol <= lo || vol >= hi) {
            if (v->ramp_ctrl & VC_IRQ)
                v->ramp_ctrl |= VC_PEND;
            if (v->ramp_ctrl & VC_LOOP) {
                if (v->ramp_ctrl & VC_BIDIR)
                    v->ramp_ctrl ^= VC_DEC;
                else
                    vol = (v->ramp_ctrl & VC_DEC) ? hi : lo;
            } else {
                vol = vol <= lo ? lo : hi;
                v->ramp_ctrl |= VC_STOPPED;
            }
        }
        if (vol < 0)
            vol = 0;
        if (vol > 0xFFF)
            vol = 0xFFF;
        v->vol = (uint16_t)(vol << 4);
        if (v->ramp_ctrl & VC_STOPPED)
            break;
    }
}

static void timers(gf1_t *g, double us)
{
    double p1 = (256.0 - g->t1_count) * 80.0;
    double p2 = (256.0 - g->t2_count) * 320.0;

    if (g->timer_run & 1u) {
        g->t1_us += us;
        while (g->t1_us >= p1) {
            g->t1_us -= p1;
            if (!(g->timer_mask & 0x40u))
                g->adlib_flags |= 0x40u;
            if (g->timer_ctl & GF1_IRQ_T1)
                g->irq_status |= GF1_IRQ_T1;
        }
    }
    if (g->timer_run & 2u) {
        g->t2_us += us;
        while (g->t2_us >= p2) {
            g->t2_us -= p2;
            if (!(g->timer_mask & 0x20u))
                g->adlib_flags |= 0x20u;
            if (g->timer_ctl & GF1_IRQ_T2)
                g->irq_status |= GF1_IRQ_T2;
        }
    }
}

void gf1_render(gf1_t *g, int16_t *lr, uint32_t frames, uint32_t out_rate)
{
    double   ratio = (double)gf1_mix_rate(g) / (double)out_rate;  /* chip samples / frame */
    int      audible = (g->reset & 0x03u) == 0x03u && !(g->mix_ctrl & 0x02u);
    uint32_t i;
    int      n;

    if (out_rate == 0)
        return;
    for (i = 0; i < frames; i++) {
        double l = 0.0, r = 0.0;
        for (n = 0; n < g->active; n++) {
            gf1_voice_t *v = &g->v[n];
            voice_ramp(v, ratio);
            if (!(v->ctrl & VC_STOPPED) && (g->reset & 1u)) {
                uint32_t a = (uint32_t)v->pos;
                double   f = v->pos - (double)a;
                double   s0 = (double)(int8_t)g->dram[a & DRAM_MASK];
                double   s1 = (double)(int8_t)g->dram[(a + 1u) & DRAM_MASK];
                double   s  = (s0 + (s1 - s0) * f) * 256.0 * vol_gain(v->vol);
                l += s * (15.0 - v->pan) / 15.0;
                r += s * v->pan / 15.0;
                v->pos += ((v->ctrl & VC_DEC) ? -1.0 : 1.0) * (double)(v->fc >> 1) / 512.0 * ratio;
                voice_bounds(v);
            }
        }
        if (!audible)
            l = r = 0.0;
        lr[i * 2]     = (int16_t)(l > 32767.0 ? 32767 : (l < -32768.0 ? -32768 : l));
        lr[i * 2 + 1] = (int16_t)(r > 32767.0 ? 32767 : (r < -32768.0 ? -32768 : r));
    }
    timers(g, (double)frames * 1000000.0 / (double)out_rate);
    update_irq(g);
}
