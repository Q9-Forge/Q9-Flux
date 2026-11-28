//-------------------------------------------------------------------------------------------------
// File:        q9_gf1.c
//
// Description: Q9-Flux-68k bus device adapter for the Gravis UltraSound GF1, see q9_gf1.h.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: port window, IRQ, mixer source                          | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_gf1.h"
#include <stddef.h>

int q9_gf1_init(q9_gf1_t *gus)
{
    if (!gus)
        return -1;
    gf1_init(&gus->chip);
    return 0;
}

void q9_gf1_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    q9_gf1_t *gus = (q9_gf1_t *)state;
    gf1_render(&gus->chip, lr, frames, rate);
}

static uint8_t gf1_dev_read8(q9_device_t *dev, uint32_t addr)
{
    q9_gf1_t *gus = (q9_gf1_t *)dev->state;
    return gf1_read(&gus->chip, (addr - dev->base) & 0x1Fu);
}

static void gf1_dev_write8(q9_device_t *dev, uint32_t addr, uint8_t val)
{
    q9_gf1_t *gus = (q9_gf1_t *)dev->state;
    gf1_write(&gus->chip, (addr - dev->base) & 0x1Fu, val);
}

static int gf1_dev_irq_pending(q9_device_t *dev)
{
    const q9_gf1_t *gus = (const q9_gf1_t *)dev->state;
    return gf1_irq_pending(&gus->chip);
}

static void gf1_dev_reset(q9_device_t *dev)
{
    q9_gf1_t *gus = (q9_gf1_t *)dev->state;
    gf1_init(&gus->chip);
}

const q9_device_vtable_t q9_devtype_gf1 = {
    .read8         = gf1_dev_read8,
    .write8        = gf1_dev_write8,
    .read16        = NULL,
    .write16       = NULL,
    .read32        = NULL,
    .write32       = NULL,
    .poll          = NULL,                     /* time comes from the host mixer         */
    .irq_pending   = gf1_dev_irq_pending,
    .reset         = gf1_dev_reset,
    .irq_vector_fn = NULL,
};

const q9_devdesc_t q9_devdesc_gf1 = {
    .type              = "gf1",
    .desc              = "Gravis UltraSound GF1: 32 sample voices, 1 MB DRAM, timers",
    .vt                = &q9_devtype_gf1,
    .use_table_default = 1,
    .extra_fields      = NULL,
    .extra_field_count = 0,
};
