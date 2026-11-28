//-------------------------------------------------------------------------------------------------
// File:        q9_vs1053.h
//
// Description: Q9-Flux-68k bus device adapter for the VLSI VS1053b audio decoder (core:
//              Q9-Flux-Devices/vs1053). On the real chip SCI and SDI are SPI buses; here the
//              chip sits directly on the 68k bus (like the MP3 add-ons of the 1990s on a
//              parallel port), one 256-byte I/O slot at Q9_VS1053_BASE:
//
//                +0  SCI_ADDR   r/w  SCI register number 0..15
//                +2  SCI_DATA   r/w  high byte (a write is latched)
//                +3  SCI_DATA   r/w  low byte (a write stores the latched high byte + this
//                                    byte into the selected register); a 16-bit access at +2
//                                    does both
//                +4  STATUS     r    bit 0 DREQ (at least 32 bytes free), bit 1 = IRQ enabled
//                +5  CONTROL    r/w  bit 0 DREQ interrupt enable
//                +6  SDI_DATA   w    one byte of the audio stream (dropped if the buffer is
//                                    full: wait for DREQ)
//
//              Interrupt: level 1, vector 0x82, level-held while DREQ is high and enabled. A
//              driver enables it before it sleeps and disables it in the handler.
//              Sound and time: source of the host mixer (mixer.h), see q9_vs1053_render().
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

#ifndef Q9_DEV_VS1053_H
#define Q9_DEV_VS1053_H

#include <stdint.h>
#include "../../kernel/devreg.h"
#include "../../kernel/devdesc.h"
#include "../../../../Q9-Flux-Devices/vs1053/src/vs1053.h"

#define Q9_VS1053_BASE        0xFFFF5000u
#define Q9_VS1053_SIZE        0x100u
#define Q9_VS1053_IRQ_LEVEL   1
#define Q9_VS1053_IRQ_VECTOR  0x82

#define Q9_VS1053_REG_SCIADDR 0
#define Q9_VS1053_REG_SCIHI   2
#define Q9_VS1053_REG_SCILO   3
#define Q9_VS1053_REG_STATUS  4
#define Q9_VS1053_REG_CONTROL 5
#define Q9_VS1053_REG_SDI     6

#define Q9_VS1053_ST_DREQ     0x01u
#define Q9_VS1053_ST_IRQEN    0x02u
#define Q9_VS1053_CTL_IRQEN   0x01u

typedef struct {
    vs1053_t chip;
    uint8_t  sci_addr;
    uint8_t  sci_hi;          /* latched high byte of an SCI write                        */
    uint8_t  control;
} q9_vs1053_t;

int  q9_vs1053_init(q9_vs1053_t *vs);
void q9_vs1053_render(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

extern const q9_device_vtable_t q9_devtype_vs1053;
extern const q9_devdesc_t       q9_devdesc_vs1053;

#endif /* Q9_DEV_VS1053_H */
