//-------------------------------------------------------------------------------------------------
// File:        gf1.h
//
// Description: Target-agnostic emulation of the Gravis UltraSound GF1 synthesizer as a host
//              program sees it: 32 sample voices playing 8-bit signed samples from 1 MB on-board
//              DRAM with free start, loop start and loop end addresses (forward, looped,
//              bidirectional), frequency control, 12-bit logarithmic volume with volume ramps,
//              16-step panning, the active-voice register that sets the mixing rate
//              (617400 Hz / voices), the two timers with IRQ, DRAM access through the I/O ports.
//              No host malloc (the DRAM is part of the state).
//
//              Ports (offsets of the ISA ports 2X0..3X7, see GUS SDK): 0x00 mix control (2X0,
//              bit 1 = line out off), 0x06 IRQ status (2X6), 0x08/0x09 timer select/data (2X8/2X9,
//              AdLib style), 0x12 voice select (3X2), 0x13 register select (3X3), 0x14 data low
//              (3X4, latched), 0x15 data high (3X5: commits a 16-bit register with the latched low
//              byte, or an 8-bit register alone), 0x17 DRAM data (3X7, at the address of
//              registers 0x43/0x44, no auto-increment).
//
//              Registers: voice 0x00-0x0E write, 0x80-0x8F read; global 0x41-0x4C. Addresses in
//              0x02-0x05 and 0x0A/0x0B are the GF1 20.9 format: high register = address bits 19..7,
//              low register bits 15..9 = address bits 6..0, bits 8..0 = fraction (current address
//              only). Frequency control: increment per mixing sample = FC / 1024 samples.
//              Volume 0x09: bits 15..4 = 4-bit exponent + 8-bit mantissa, gain =
//              (256 + m) * 2^e / 2^24 (0xFFF0 is about 1.0, every exponent step 6 dB).
//              Timers: 0x46/0x47 count (period (256 - n) * 80 us / 320 us), 0x45 bit 2/3 enables
//              the IRQ (writing the bit 0 acknowledges it), started with 2X8 = 4, 2X9 bit 0/1.
//              Reset register 0x4C: bit 0 run, bit 1 DAC on, bit 2 IRQ on.
//
//              Not emulated: 16-bit samples, DMA, MIDI, joystick, sampling (recording), the exact
//              ramp timing; volume ramps, wave IRQs and the timers follow the SDK description.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: voices, DRAM, volume/ramps, pan, timers, IRQ            | ada
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_GF1_H
#define Q9_GF1_H

#include <stdint.h>

#define GF1_DRAM_SIZE  (1u << 20)
#define GF1_VOICES     32

/* port offsets */
#define GF1_P_MIX      0x00
#define GF1_P_IRQSTAT  0x06
#define GF1_P_TSEL     0x08
#define GF1_P_TDATA    0x09
#define GF1_P_VOICE    0x12
#define GF1_P_REG      0x13
#define GF1_P_DATALO   0x14
#define GF1_P_DATAHI   0x15
#define GF1_P_DRAM     0x17

/* IRQ status bits (2X6) */
#define GF1_IRQ_T1     0x04
#define GF1_IRQ_T2     0x08
#define GF1_IRQ_WAVE   0x20
#define GF1_IRQ_RAMP   0x40

typedef struct {
    uint8_t  ctrl;              /* 0x00: 0 stopped,1 stop,2 16-bit,3 loop,4 bidir,5 IRQ,6 dir,7 pend */
    uint16_t fc;                /* 0x01 frequency control                                     */
    uint16_t start_hi, start_lo;/* 0x02/0x03 loop start                                       */
    uint16_t end_hi, end_lo;    /* 0x04/0x05 loop end                                         */
    uint8_t  ramp_rate;         /* 0x06                                                       */
    uint8_t  ramp_start;        /* 0x07                                                       */
    uint8_t  ramp_end;          /* 0x08                                                       */
    uint16_t vol;               /* 0x09 current volume                                        */
    double   pos;               /* 0x0A/0x0B current address, in samples                      */
    uint8_t  pan;               /* 0x0C 0..15                                                  */
    uint8_t  ramp_ctrl;         /* 0x0D: 0 stopped,1 stop,3 loop,4 bidir,5 IRQ,6 dir,7 pend    */
    double   ramp_acc;
} gf1_voice_t;

typedef struct gf1 {
    uint8_t     dram[GF1_DRAM_SIZE];
    gf1_voice_t v[GF1_VOICES];
    uint8_t     voice_sel;
    uint8_t     reg_sel;
    uint8_t     data_lo;        /* latched 3X4 write                                          */
    uint8_t     active;         /* active voices 14..32                                       */
    uint8_t     reset;          /* 0x4C                                                       */
    uint32_t    dram_addr;      /* 0x43/0x44                                                  */
    uint8_t     timer_ctl;      /* 0x45                                                       */
    uint8_t     t1_count;       /* 0x46                                                       */
    uint8_t     t2_count;       /* 0x47                                                       */
    uint8_t     tsel;           /* 2X8 select                                                 */
    uint8_t     timer_run;      /* bit 0 timer 1, bit 1 timer 2                               */
    uint8_t     timer_mask;     /* 0x40 mask timer 1, 0x20 mask timer 2                       */
    uint8_t     adlib_flags;    /* 0x40 timer 1 expired, 0x20 timer 2 expired                 */
    double      t1_us;          /* time since the last expiry                                 */
    double      t2_us;
    uint8_t     irq_status;     /* 2X6                                                        */
    uint8_t     mix_ctrl;       /* 2X0                                                        */
    uint8_t     other[16];      /* 0x41..0x4C registers that are only stored                  */
} gf1_t;

void     gf1_init(gf1_t *g);                                   /* power-on state, DRAM 0      */
void     gf1_reset(gf1_t *g);                                  /* register reset, DRAM kept   */
uint8_t  gf1_read(gf1_t *g, unsigned port);                    /* port offset, see above      */
void     gf1_write(gf1_t *g, unsigned port, uint8_t val);
int      gf1_irq_pending(const gf1_t *g);
uint32_t gf1_mix_rate(const gf1_t *g);                         /* 617400 / active voices      */

/* Render 'frames' stereo frames at 'out_rate' Hz; advances voices, ramps and timers. */
void     gf1_render(gf1_t *g, int16_t *lr, uint32_t frames, uint32_t out_rate);

#endif /* Q9_GF1_H */
