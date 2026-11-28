//-------------------------------------------------------------------------------------------------
// File:        q9_i82786.h
//
// Description: Q9-Flux-68k bus device adapter for the Intel A82786 CHMOS Graphics Coprocessor
//              (wraps Q9-Flux-Devices/i82786 into q9_device_vtable_t and q9_devdesc_t).
//              Default board base address is 0xFC000000 (2 MB VRAM window, IRQ level 2,
//              vector 0x80 matching VCS OS-9 Windows V3.3 g.a).
// Owner:       afoe / ida
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Initial Version: Q9-Flux-68k device adapter at 0xFC000000                | ida
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_DEV_I82786_H
#define Q9_DEV_I82786_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../../../../Q9-Flux-Devices/i82786/src/i82786.h"

#define Q9_I82786_BASE              0xFC000000u
#define Q9_I82786_DEFAULT_VRAM_SIZE (4u * 1024u * 1024u)  /* 4 MB max (real 22-bit 82786 limit)  */
#define Q9_I82786_MAX_SCANOUT       (1920u * 1080u)       /* Up to 1920x1080 Full HD 8-bpp       */
#define Q9_I82786_IRQ_LEVEL         2
#define Q9_I82786_IRQ_VECTOR        0x80
#define Q9_I82786_VSYNC_MS          33u                   /* ~30 Hz scanout / VSYNC tick         */
#define Q9_I82786_GP_BUDGET         256u                  /* GP commands executed per poll       */

//-------------------------------------------------------------------------------------------------
// Q9-Flux-68k i82786 device wrapper state (must be statically allocated, no malloc)
//-------------------------------------------------------------------------------------------------
typedef struct {
    i82786_t            chip;
    uint8_t             scanout[Q9_I82786_MAX_SCANOUT];
    i82786_dirty_rect_t last_dirty;
    uint32_t            last_vsync_ms;
    int                 has_vsync;
} q9_i82786_t;

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_init
// Description: Initialize the Q9-Flux-68k i82786 adapter with an external static VRAM buffer.
// Parameter:   q9_i82786_t *gdp                        adapter state (static, no malloc)
//              uint8_t *vram                           externally provided VRAM buffer
//              uint32_t vram_size                      VRAM size in bytes (<= 4 MB)
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int q9_i82786_init(q9_i82786_t *gdp, uint8_t *vram, uint32_t vram_size);

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_size
// Description: Return the mapped address window size of the i82786 board in bytes.
// Parameter:   const q9_i82786_t *gdp                  adapter state
// Return:      uint32_t                                window size in bytes
//-------------------------------------------------------------------------------------------------
uint32_t q9_i82786_size(const q9_i82786_t *gdp);

//-------------------------------------------------------------------------------------------------
// Function:    q9_i82786_inject_mouse
// Description: Forward a host pointer position and button bitmask (1=L, 2=M, 4=R) into the
//              on-board SC2661 EPCI UART as a 5-byte Mouse Systems (Genius) packet.
// Parameter:   q9_i82786_t *gdp                        adapter state
//              uint16_t x                              screen X coordinate
//              uint16_t y                              screen Y coordinate
//              uint8_t buttons                         button bitmask (1=left, 2=middle, 4=right)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void q9_i82786_inject_mouse(q9_i82786_t *gdp, uint16_t x, uint16_t y, uint8_t buttons);

extern const q9_device_vtable_t q9_devtype_i82786;
extern const q9_devdesc_t       q9_devdesc_i82786;

#endif /* Q9_DEV_I82786_H */
