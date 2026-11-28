//-------------------------------------------------------------------------------------------------
// File:        q9_ym2151.c
//
// Description: Q9-Flux-68k bus device adapter for the Yamaha YM2151, see q9_ym2151.h.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: register window, timer IRQ, real-time rendering         | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_ym2151.h"
#include <string.h>

#define CHUNK_FRAMES 256u

int q9_ym2151_init(q9_ym2151_t *opm, q9_audioout_t *out)
{
    if (!opm)
        return -1;
    memset(opm, 0, sizeof(*opm));
    ym2151_init(&opm->chip, YM2151_CLOCK_DEFAULT);
    opm->out = out;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Bus access: A0 of the address selects the chip register (0 = address, 1 = data); reads
// return the status at either address. 16/32-bit accesses are split into bytes by devreg.c.
//-------------------------------------------------------------------------------------------------
static uint8_t ym2151_dev_read8(q9_device_t *dev, uint32_t addr)
{
    const q9_ym2151_t *opm = (const q9_ym2151_t *)dev->state;
    return ym2151_read(&opm->chip, (addr - dev->base) & 1u);
}

static void ym2151_dev_write8(q9_device_t *dev, uint32_t addr, uint8_t val)
{
    q9_ym2151_t *opm = (q9_ym2151_t *)dev->state;
    ym2151_write(&opm->chip, (addr - dev->base) & 1u, val);
}

//-------------------------------------------------------------------------------------------------
// Silence ahead of the sound, so that the host can take a little more than we deliver per poll
// without running dry (at the start and again after an underrun).
//-------------------------------------------------------------------------------------------------
static void keep_cushion(q9_audioout_t *out)
{
    static const int16_t zero[CHUNK_FRAMES * 2u];
    uint32_t want = Q9_AUDIOOUT_RATE / 1000u * Q9_YM2151_CUSHION_MS;

    if (q9_audioout_queued(out) >= Q9_AUDIOOUT_RATE / 1000u * 5u)
        return;
    while (want > 0) {
        uint32_t n = want < CHUNK_FRAMES ? want : CHUNK_FRAMES;
        if (q9_audioout_write(out, zero, n) == 0)
            break;
        want -= n;
    }
}

//-------------------------------------------------------------------------------------------------
// Main-loop poll: render the chip samples for the time since the last poll.
//-------------------------------------------------------------------------------------------------
static void ym2151_dev_poll(q9_device_t *dev, uint32_t now_ms)
{
    q9_ym2151_t *opm = (q9_ym2151_t *)dev->state;
    int16_t      buf[CHUNK_FRAMES * 2u];
    uint32_t     elapsed;
    uint32_t     frames;
    int          audible;

    if (!opm->started) {
        opm->started = 1;
        opm->last_ms = now_ms;
        return;
    }
    elapsed = now_ms - opm->last_ms;
    if (elapsed == 0)
        return;
    opm->last_ms = now_ms;
    if (elapsed > Q9_YM2151_MAX_CATCHUP_MS)
        elapsed = Q9_YM2151_MAX_CATCHUP_MS;

    frames     = (elapsed * Q9_AUDIOOUT_RATE + opm->frac) / 1000u;
    opm->frac  = (elapsed * Q9_AUDIOOUT_RATE + opm->frac) % 1000u;
    audible    = opm->out && opm->out->open;
    if (audible)
        keep_cushion(opm->out);
    while (frames > 0) {
        uint32_t n = frames < CHUNK_FRAMES ? frames : CHUNK_FRAMES;
        ym2151_render(&opm->chip, buf, n, Q9_AUDIOOUT_RATE);
        if (audible)
            (void)q9_audioout_write(opm->out, buf, n);  /* full: drop, the host clock drifts   */
        frames -= n;
    }
}

static int ym2151_dev_irq_pending(q9_device_t *dev)
{
    const q9_ym2151_t *opm = (const q9_ym2151_t *)dev->state;
    return ym2151_irq_pending(&opm->chip);
}

static void ym2151_dev_reset(q9_device_t *dev)
{
    q9_ym2151_t *opm = (q9_ym2151_t *)dev->state;
    ym2151_reset(&opm->chip);
}

const q9_device_vtable_t q9_devtype_ym2151 = {
    .read8         = ym2151_dev_read8,
    .write8        = ym2151_dev_write8,
    .read16        = NULL,
    .write16       = NULL,
    .read32        = NULL,
    .write32       = NULL,
    .poll          = ym2151_dev_poll,
    .irq_pending   = ym2151_dev_irq_pending,
    .reset         = ym2151_dev_reset,
    .irq_vector_fn = NULL,
};

const q9_devdesc_t q9_devdesc_ym2151 = {
    .type              = "ym2151",
    .desc              = "Yamaha YM2151 (OPM) FM sound chip, 8 voices, timers A/B",
    .vt                = &q9_devtype_ym2151,
    .use_table_default = 1,
    .extra_fields      = NULL,
    .extra_field_count = 0,
};
