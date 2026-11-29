//-------------------------------------------------------------------------------------------------
// File:        q9_ym2151.h
//
// Description: Q9-Flux-68k bus device adapter for the Yamaha YM2151 (OPM) FM sound chip
//              (core: Q9-Flux-Devices/ym2151). Maps the chip's two registers into one 256-byte
//              I/O slot (even address = address register, odd address = data register, read =
//              status, mirrored over the slot) and raises the timer IRQ.
//
//              Sound and time: the chip is a source of the host mixer (mixer.h). The mixer
//              calls q9_ym2151_render() with the frames for the wall-clock time since the last
//              main-loop round, so timers A/B and the IRQ run in real time even without an
//              audio device.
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

#ifndef Q9_DEV_YM2151_H
#define Q9_DEV_YM2151_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../../../../Q9-Flux-Devices/ym2151/src/ym2151.h"

#define Q9_YM2151_BASE           0xFFFFB000u    /* free I/O slot in the $FFFF cluster            */
#define Q9_YM2151_SIZE           0x100u         /* one slot; A0 selects address/data register   */
#define Q9_YM2151_IRQ_LEVEL      1
#define Q9_YM2151_IRQ_VECTOR     0x81           /* next to the i82786 (0x80)                     */

//-------------------------------------------------------------------------------------------------
// Adapter state (static, no malloc)
//-------------------------------------------------------------------------------------------------
typedef struct {
    ym2151_t chip;
} q9_ym2151_t;

//-------------------------------------------------------------------------------------------------
// Function:    q9_ym2151_init
// Description: Initialize the adapter and the chip (3.579545 MHz).
// Parameter:   q9_ym2151_t *opm                        adapter state
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int q9_ym2151_init(q9_ym2151_t *opm);

//-------------------------------------------------------------------------------------------------
// Function:    q9_ym2151_render
// Description: Mixer source (q9_mix_render_fn): render 'frames' stereo frames at 'rate' Hz;
//              advances envelopes, LFO and timers.
// Parameter:   void *state                             q9_ym2151_t
//              int16_t *lr / uint32_t frames / uint32_t rate
// Return:      void
//-------------------------------------------------------------------------------------------------
void q9_ym2151_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

extern const q9_device_vtable_t q9_devtype_ym2151;
extern const q9_devdesc_t       q9_devdesc_ym2151;

#endif /* Q9_DEV_YM2151_H */
