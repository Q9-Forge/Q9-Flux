//-------------------------------------------------------------------------------------------------
// File:        q9_ym2151.h
//
// Description: Q9-Flux-68k bus device adapter for the Yamaha YM2151 (OPM) FM sound chip
//              (core: Q9-Flux-Devices/ym2151). Maps the chip's two registers into one 256-byte
//              I/O slot (even address = address register, odd address = data register, read =
//              status, mirrored over the slot), raises the timer IRQ and renders the sound in
//              wall-clock time into the host audio output (audioout.h).
//
//              Timing: every main-loop poll renders the chip samples for the milliseconds since
//              the last poll, so timers A/B and the IRQ run in real time even without an audio
//              device. After a long stop (debugger) at most Q9_YM2151_MAX_CATCHUP_MS are made up.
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

#ifndef Q9_DEV_YM2151_H
#define Q9_DEV_YM2151_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../audioout/audioout.h"
#include "../../../../Q9-Flux-Devices/ym2151/src/ym2151.h"

#define Q9_YM2151_BASE           0xFFFFB000u    /* free I/O slot in the $FFFF cluster            */
#define Q9_YM2151_SIZE           0x100u         /* one slot; A0 selects address/data register   */
#define Q9_YM2151_IRQ_LEVEL      1
#define Q9_YM2151_IRQ_VECTOR     0x81           /* next to the i82786 (0x80)                     */
#define Q9_YM2151_MAX_CATCHUP_MS 100u
#define Q9_YM2151_CUSHION_MS     40u            /* audio buffered ahead against host jitter      */

//-------------------------------------------------------------------------------------------------
// Adapter state (static, no malloc)
//-------------------------------------------------------------------------------------------------
typedef struct {
    ym2151_t       chip;
    q9_audioout_t *out;        /* host output; NULL or not open: rendered sound is discarded   */
    uint32_t       last_ms;    /* host time of the last poll                                   */
    uint32_t       frac;       /* remainder of elapsed_ms * rate / 1000                        */
    int            started;
} q9_ym2151_t;

//-------------------------------------------------------------------------------------------------
// Function:    q9_ym2151_init
// Description: Initialize the adapter and the chip (3.579545 MHz).
// Parameter:   q9_ym2151_t *opm                        adapter state
//              q9_audioout_t *out                      host audio output (may be NULL)
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int q9_ym2151_init(q9_ym2151_t *opm, q9_audioout_t *out);

extern const q9_device_vtable_t q9_devtype_ym2151;
extern const q9_devdesc_t       q9_devdesc_ym2151;

#endif /* Q9_DEV_YM2151_H */
