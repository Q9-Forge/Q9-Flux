//-------------------------------------------------------------------------------------------------
// File:        q9_ym2151.c
//
// Description: Q9-Flux-68k bus device adapter for the Yamaha YM2151, see q9_ym2151.h.
// Owner:       afoe / ada
// Version:     0.20
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: register window, timer IRQ, real-time rendering         | ada
// 26-11-28| 0.20| Timing and output moved to the host mixer (mixer.h); render function     | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_ym2151.h"
#include <string.h>

int q9_ym2151_init(q9_ym2151_t *opm)
{
    if (!opm)
        return -1;
    memset(opm, 0, sizeof(*opm));
    ym2151_init(&opm->chip, YM2151_CLOCK_DEFAULT);
    return 0;
}

void q9_ym2151_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    q9_ym2151_t *opm = (q9_ym2151_t *)state;
    ym2151_render(&opm->chip, lr, frames, rate);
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
    .poll          = NULL,                     /* time comes from the host mixer         */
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
