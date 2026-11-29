//-------------------------------------------------------------------------------------------------
// File:        q9_vs1053.c
//
// Description: Q9-Flux-68k bus device adapter for the VLSI VS1053b, see q9_vs1053.h.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: SCI/SDI window, DREQ interrupt, mixer source            | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_vs1053.h"
#include <string.h>

int q9_vs1053_init(q9_vs1053_t *vs)
{
    if (!vs)
        return -1;
    memset(vs, 0, sizeof(*vs));
    vs1053_init(&vs->chip);
    return 0;
}

void q9_vs1053_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    q9_vs1053_t *vs = (q9_vs1053_t *)state;
    vs1053_render(&vs->chip, lr, frames, rate);
}

static uint8_t vs1053_dev_read8(q9_device_t *dev, uint32_t addr)
{
    const q9_vs1053_t *vs = (const q9_vs1053_t *)dev->state;

    switch ((addr - dev->base) & 7u) {
    case Q9_VS1053_REG_SCIADDR:
        return vs->sci_addr;
    case Q9_VS1053_REG_SCIHI:
        return (uint8_t)(vs1053_sci_read(&vs->chip, vs->sci_addr) >> 8);
    case Q9_VS1053_REG_SCILO:
        return (uint8_t)vs1053_sci_read(&vs->chip, vs->sci_addr);
    case Q9_VS1053_REG_STATUS:
        return (uint8_t)((vs1053_dreq(&vs->chip) ? Q9_VS1053_ST_DREQ : 0u) |
                         ((vs->control & Q9_VS1053_CTL_IRQEN) ? Q9_VS1053_ST_IRQEN : 0u));
    case Q9_VS1053_REG_CONTROL:
        return vs->control;
    default:
        return 0;
    }
}

static void vs1053_dev_write8(q9_device_t *dev, uint32_t addr, uint8_t val)
{
    q9_vs1053_t *vs = (q9_vs1053_t *)dev->state;

    switch ((addr - dev->base) & 7u) {
    case Q9_VS1053_REG_SCIADDR:
        vs->sci_addr = val & 15u;
        break;
    case Q9_VS1053_REG_SCIHI:
        vs->sci_hi = val;
        break;
    case Q9_VS1053_REG_SCILO:
        vs1053_sci_write(&vs->chip, vs->sci_addr, (uint16_t)((vs->sci_hi << 8) | val));
        break;
    case Q9_VS1053_REG_CONTROL:
        vs->control = val & Q9_VS1053_CTL_IRQEN;
        break;
    case Q9_VS1053_REG_SDI:
        (void)vs1053_sdi_write(&vs->chip, &val, 1);
        break;
    default:
        break;
    }
}

static int vs1053_dev_irq_pending(q9_device_t *dev)
{
    const q9_vs1053_t *vs = (const q9_vs1053_t *)dev->state;
    return (vs->control & Q9_VS1053_CTL_IRQEN) && vs1053_dreq(&vs->chip);
}

static void vs1053_dev_reset(q9_device_t *dev)
{
    q9_vs1053_t *vs = (q9_vs1053_t *)dev->state;
    vs1053_reset(&vs->chip);
    vs->sci_addr = 0;
    vs->sci_hi   = 0;
    vs->control  = 0;
}

const q9_device_vtable_t q9_devtype_vs1053 = {
    .read8         = vs1053_dev_read8,
    .write8        = vs1053_dev_write8,
    .read16        = NULL,
    .write16       = NULL,
    .read32        = NULL,
    .write32       = NULL,
    .poll          = NULL,                     /* time comes from the host mixer         */
    .irq_pending   = vs1053_dev_irq_pending,
    .reset         = vs1053_dev_reset,
    .irq_vector_fn = NULL,
};

const q9_devdesc_t q9_devdesc_vs1053 = {
    .type              = "vs1053",
    .desc              = "VLSI VS1053b audio decoder (MP3/WAV), SCI/SDI on the bus, DREQ IRQ",
    .vt                = &q9_devtype_vs1053,
    .use_table_default = 1,
    .extra_fields      = NULL,
    .extra_field_count = 0,
};
