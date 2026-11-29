//-------------------------------------------------------------------------------------------------
// File:        q9_i82786.c
//
// Description: Q9-Flux-68k bus device adapter implementation for the Intel A82786 Graphics
//              Coprocessor. Bridges q9_device_vtable_t (read/write 8/16/32, poll, irq_pending,
//              reset) to the target-agnostic i82786 core in Q9-Flux-Devices/i82786.
// Owner:       afoe / ida
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Initial Version: Q9-Flux-68k vtable and devdesc adapter                  | ida
//---------+-----+--------------------------------------------------------------------------+------

#include "q9_i82786.h"
#include <string.h>

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_init
// Description: Initialize the Q9-Flux-68k i82786 wrapper and underlying chip state.
// Parameter:   q9_i82786_t *gdp                        adapter state
//              uint8_t *vram                           externally allocated VRAM buffer
//              uint32_t vram_size                      VRAM size in bytes (<= 4 MB)
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int q9_i82786_init(q9_i82786_t *gdp, uint8_t *vram, uint32_t vram_size)
{
    if (!gdp)
        return -1;
    memset(gdp, 0, sizeof(*gdp));
    return i82786_init(&gdp->chip, vram, vram_size, NULL);
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_size
// Description: Return the mapped 68k address window size in bytes.
// Parameter:   const q9_i82786_t *gdp                  adapter state
// Return:      uint32_t                                mapped size in bytes
//-------------------------------------------------------------------------------------------------
uint32_t q9_i82786_size(const q9_i82786_t *gdp)
{
    return gdp ? gdp->chip.vram_size : 0u;
}

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_inject_mouse
// Description: Forward a host pointer position and button bitmask into the 82786 on-board EPCI.
// Parameter:   q9_i82786_t *gdp                        adapter state
//              uint16_t x                              screen X coordinate
//              uint16_t y                              screen Y coordinate
//              uint8_t buttons                         button bitmask (1=left, 2=middle, 4=right)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void q9_i82786_inject_mouse(q9_i82786_t *gdp, uint16_t x, uint16_t y, uint8_t buttons)
{
    if (!gdp)
        return;
    i82786_inject_mouse(&gdp->chip, x, y, buttons);
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dev_read8 / write8 / read16 / write16 / read32 / write32
// Description: Q9-Flux-68k vtable bus access hooks forwarding relative offsets to the 82786 core.
// Parameter:   q9_device_t *dev                        device registry entry
//              uint32_t addr                           absolute 68k bus address
//              uint8_t / uint16_t / uint32_t val       value to write (write hooks only)
// Return:      uint8_t / uint16_t / uint32_t / void    value read or void
//-------------------------------------------------------------------------------------------------
static uint8_t i82786_dev_read8(q9_device_t *dev, uint32_t addr)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    return i82786_read8(&gdp->chip, addr - dev->base);
}

static void i82786_dev_write8(q9_device_t *dev, uint32_t addr, uint8_t val)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    i82786_write8(&gdp->chip, addr - dev->base, val);
}

static uint16_t i82786_dev_read16(q9_device_t *dev, uint32_t addr)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    return i82786_read16(&gdp->chip, addr - dev->base);
}

static void i82786_dev_write16(q9_device_t *dev, uint32_t addr, uint16_t val)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    i82786_write16(&gdp->chip, addr - dev->base, val);
}

static uint32_t i82786_dev_read32(q9_device_t *dev, uint32_t addr)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    return i82786_read32(&gdp->chip, addr - dev->base);
}

static void i82786_dev_write32(q9_device_t *dev, uint32_t addr, uint32_t val)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    i82786_write32(&gdp->chip, addr - dev->base, val);
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dev_poll
// Description: Main-loop poll hook: executes pending GP command queue slices and triggers
//              periodic VSYNC ticks plus DP scanout recomposition when dirty.
// Parameter:   q9_device_t *dev                        device registry entry
//              uint32_t now_ms                         monotonic host timestamp in milliseconds
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void i82786_dev_poll(q9_device_t *dev, uint32_t now_ms)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;

    /* Advance Graphics Processor command queue */
    i82786_gp_step(&gdp->chip, Q9_I82786_GP_BUDGET);

    /* Periodic Display Processor VSYNC and dirty scanout composition */
    if (!gdp->has_vsync || (uint32_t)(now_ms - gdp->last_vsync_ms) >= Q9_I82786_VSYNC_MS) {
        gdp->last_vsync_ms = now_ms;
        gdp->has_vsync     = 1;
        i82786_vsync_tick(&gdp->chip);
        if (gdp->chip.display_dirty) {
            i82786_dirty_rect_t d;
            if (i82786_dp_render(&gdp->chip, gdp->scanout, sizeof(gdp->scanout), &d) == 0 &&
                d.valid) {
                gdp->last_dirty = d;
            }
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dev_irq_pending
// Description: Report whether the 82786 interrupt line (GI | DI) is currently asserted.
// Parameter:   q9_device_t *dev                        device registry entry
// Return:      int                                     1 if IRQ active, 0 otherwise
//-------------------------------------------------------------------------------------------------
static int i82786_dev_irq_pending(q9_device_t *dev)
{
    const q9_i82786_t *gdp = (const q9_i82786_t *)dev->state;
    return i82786_irq_pending(&gdp->chip);
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dev_reset
// Description: Reset the 82786 chip when the emulated 68k system resets.
// Parameter:   q9_device_t *dev                        device registry entry
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void i82786_dev_reset(q9_device_t *dev)
{
    q9_i82786_t *gdp = (q9_i82786_t *)dev->state;
    i82786_reset(&gdp->chip);
    gdp->last_dirty.valid = 0;
    gdp->has_vsync        = 0;
}

const q9_device_vtable_t q9_devtype_i82786 = {
    .read8         = i82786_dev_read8,
    .write8        = i82786_dev_write8,
    .read16        = i82786_dev_read16,
    .write16       = i82786_dev_write16,
    .read32        = i82786_dev_read32,
    .write32       = i82786_dev_write32,
    .poll          = i82786_dev_poll,
    .irq_pending   = i82786_dev_irq_pending,
    .reset         = i82786_dev_reset,
    .irq_vector_fn = NULL,
};

const q9_devdesc_t q9_devdesc_i82786 = {
    .type              = "i82786",
    .desc              = "Intel A82786 Graphics Coprocessor (VCS HRG 82786, CLUT + VRAM)",
    .vt                = &q9_devtype_i82786,
    .use_table_default = 0,
    .extra_fields      = NULL,
    .extra_field_count = 0,
};
