//-------------------------------------------------------------------------------------------------
// File:        q9_lmc1992.h
//
// Description: Q9-Flux-68k bus device adapter for the LMC1992-style tone control (core:
//              Q9-Flux-Devices/lmc1992). One 256-byte I/O slot at Q9_LMC1992_BASE, byte
//              registers +0 master, +1 left, +2 right, +3 bass, +4 treble, +5 input selection
//              (bit 0 YM2151, bit 1 VS1053b, bit 2 sample chip), mirrored every 8 bytes. No IRQ.
//              The adapter is the post-processor of the host mixer (mixer.h) and passes the
//              input selection on as the mixer's source mask.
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

#ifndef Q9_DEV_LMC1992_H
#define Q9_DEV_LMC1992_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../audioout/mixer.h"
#include "../../../../Q9-Flux-Devices/lmc1992/src/lmc1992.h"

#define Q9_LMC1992_BASE 0xFFFF6000u
#define Q9_LMC1992_SIZE 0x100u

typedef struct {
    lmc1992_t   chip;
    q9_mixer_t *mixer;                  /* receives the source mask; may be NULL             */
} q9_lmc1992_t;

/* Initialize and hook into the mixer as its post-processor (mixer may be NULL). */
int q9_lmc1992_init(q9_lmc1992_t *tone, q9_mixer_t *mixer);

extern const q9_device_vtable_t q9_devtype_lmc1992;
extern const q9_devdesc_t       q9_devdesc_lmc1992;

#endif /* Q9_DEV_LMC1992_H */
