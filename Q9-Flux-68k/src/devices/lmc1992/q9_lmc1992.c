//-------------------------------------------------------------------------------------------------
// File:        q9_lmc1992.c
//
// Description: Q9-Flux-68k bus device adapter for the LMC1992-style tone control, see
//              q9_lmc1992.h.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: register window, mixer post-processor and source mask   | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_lmc1992.h"
#include <string.h>

static void post(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    q9_lmc1992_t *tone = (q9_lmc1992_t *)state;
    lmc1992_process(&tone->chip, lr, frames, rate);
}

int q9_lmc1992_init(q9_lmc1992_t *tone, q9_mixer_t *mixer)
{
    if (!tone)
        return -1;
    memset(tone, 0, sizeof(*tone));
    lmc1992_init(&tone->chip);
    tone->mixer = mixer;
    if (mixer) {
        q9_mixer_set_post(mixer, post, tone);
        q9_mixer_set_mask(mixer, lmc1992_read(&tone->chip, LMC1992_INPUT));
    }
    return 0;
}

static uint8_t lmc1992_dev_read8(q9_device_t *dev, uint32_t addr)
{
    const q9_lmc1992_t *tone = (const q9_lmc1992_t *)dev->state;
    return lmc1992_read(&tone->chip, (addr - dev->base) & 7u);
}

static void lmc1992_dev_write8(q9_device_t *dev, uint32_t addr, uint8_t val)
{
    q9_lmc1992_t *tone = (q9_lmc1992_t *)dev->state;
    unsigned      reg  = (addr - dev->base) & 7u;

    lmc1992_write(&tone->chip, reg, val);
    if (reg == LMC1992_INPUT && tone->mixer)
        q9_mixer_set_mask(tone->mixer, lmc1992_read(&tone->chip, LMC1992_INPUT));
}

static void lmc1992_dev_reset(q9_device_t *dev)
{
    q9_lmc1992_t *tone = (q9_lmc1992_t *)dev->state;
    lmc1992_init(&tone->chip);
    if (tone->mixer)
        q9_mixer_set_mask(tone->mixer, lmc1992_read(&tone->chip, LMC1992_INPUT));
}

const q9_device_vtable_t q9_devtype_lmc1992 = {
    .read8         = lmc1992_dev_read8,
    .write8        = lmc1992_dev_write8,
    .read16        = NULL,
    .write16       = NULL,
    .read32        = NULL,
    .write32       = NULL,
    .poll          = NULL,
    .irq_pending   = NULL,
    .reset         = lmc1992_dev_reset,
    .irq_vector_fn = NULL,
};

const q9_devdesc_t q9_devdesc_lmc1992 = {
    .type              = "lmc1992",
    .desc              = "Tone control (LMC1992 style): volumes, bass, treble, input selection",
    .vt                = &q9_devtype_lmc1992,
    .use_table_default = 1,
    .extra_fields      = NULL,
    .extra_field_count = 0,
};
