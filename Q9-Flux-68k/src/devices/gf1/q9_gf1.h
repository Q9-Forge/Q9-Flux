//-------------------------------------------------------------------------------------------------
// File:        q9_gf1.h
//
// Description: Q9-Flux-68k bus device adapter for the Gravis UltraSound GF1 (core:
//              Q9-Flux-Devices/gf1). The ISA ports 2X0..3X7 lie in one 256-byte I/O slot at
//              Q9_GF1_BASE with their offsets (0x00 mix, 0x06 IRQ status, 0x08/0x09 timer,
//              0x12 voice, 0x13 register, 0x14/0x15 data low/high, 0x17 DRAM), mirrored every
//              32 bytes. Byte access only: a 16-bit register takes the low byte at +0x14 first,
//              then the high byte at +0x15 (ISA order, not a 68k word access).
//              Interrupt: level 1, vector 0x83, level-held while a timer, wave or ramp IRQ is
//              pending. Sound and time: source of the host mixer (mixer.h).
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

#ifndef Q9_DEV_GF1_H
#define Q9_DEV_GF1_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../../../../Q9-Flux-Devices/gf1/src/gf1.h"

#define Q9_GF1_BASE        0xFFFF7000u
#define Q9_GF1_SIZE        0x100u
#define Q9_GF1_IRQ_LEVEL   1
#define Q9_GF1_IRQ_VECTOR  0x83

typedef struct {
    gf1_t chip;               /* contains the 1 MB DRAM: allocate statically               */
} q9_gf1_t;

int  q9_gf1_init(q9_gf1_t *gus);
void q9_gf1_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

extern const q9_device_vtable_t q9_devtype_gf1;
extern const q9_devdesc_t       q9_devdesc_gf1;

#endif /* Q9_DEV_GF1_H */
