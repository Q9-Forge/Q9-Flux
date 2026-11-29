//-------------------------------------------------------------------------------------------------
// File:        test_gf1.c
//
// Description: Unit tests for the GF1 core: DRAM through the ports, pitch of a looped voice at
//              14 and 32 active voices, one-shot stop, volume and panning, timer 2 with IRQ and
//              acknowledge, wave IRQ with the IRQ source register, volume ramp.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version                                                          | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "gf1.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(cond, ...)                                                                      \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                       \
            printf(__VA_ARGS__);                                                              \
            printf("\n");                                                                     \
            failures++;                                                                       \
        }                                                                                     \
    } while (0)

#define RATE 48000u

static gf1_t   g;
static int16_t buf[2u * RATE];

static void sel(unsigned voice) { gf1_write(&g, GF1_P_VOICE, (uint8_t)voice); }
static void wr8(unsigned reg, unsigned val)
{
    gf1_write(&g, GF1_P_REG, (uint8_t)reg);
    gf1_write(&g, GF1_P_DATAHI, (uint8_t)val);
}
static void wr16(unsigned reg, unsigned val)
{
    gf1_write(&g, GF1_P_REG, (uint8_t)reg);
    gf1_write(&g, GF1_P_DATALO, (uint8_t)val);
    gf1_write(&g, GF1_P_DATAHI, (uint8_t)(val >> 8));
}
static unsigned rd16(unsigned reg)
{
    gf1_write(&g, GF1_P_REG, (uint8_t)reg);
    return gf1_read(&g, GF1_P_DATALO) | (gf1_read(&g, GF1_P_DATAHI) << 8);
}
static void poke(uint32_t a, uint8_t v)
{
    wr16(0x43, a & 0xFFFFu);
    wr8(0x44, a >> 16);
    gf1_write(&g, GF1_P_DRAM, v);
}
static uint8_t peek(uint32_t a)
{
    wr16(0x43, a & 0xFFFFu);
    wr8(0x44, a >> 16);
    return gf1_read(&g, GF1_P_DRAM);
}
static void set_addr(unsigned hi_reg, uint32_t a)      /* 20-bit address, no fraction       */
{
    wr16(hi_reg, (a >> 7) & 0x1FFFu);
    wr16(hi_reg + 1u, (a & 0x7Fu) << 9);
}

static int crossings(uint32_t from, uint32_t n, int c)
{
    int k = 0;
    uint32_t i;
    for (i = from + 1; i < from + n; i++)
        if (buf[(i - 1) * 2 + (uint32_t)c] < 0 && buf[i * 2 + (uint32_t)c] >= 0)
            k++;
    return k;
}

static int peak(uint32_t from, uint32_t n, int c)
{
    int p = 0;
    uint32_t i;
    for (i = from; i < from + n; i++)
        if (abs(buf[i * 2 + (uint32_t)c]) > p)
            p = abs(buf[i * 2 + (uint32_t)c]);
    return p;
}

/* voice 0: 32-byte square wave at 0x1000, looped, 'hz' at the current mixing rate */
static void square_voice(double hz, unsigned vol, unsigned pan, int loop)
{
    unsigned fc;
    uint32_t i;
    for (i = 0; i < 32; i++)
        poke(0x1000 + i, i < 16 ? 100 : (uint8_t)-100);
    fc = (unsigned)(hz * 32.0 / gf1_mix_rate(&g) * 1024.0 + 0.5) & ~1u;
    sel(0);
    set_addr(0x02, 0x1000);
    set_addr(0x04, 0x1020);
    set_addr(0x0A, 0x1000);
    wr16(0x01, fc);
    wr16(0x09, vol);
    wr8(0x0C, pan);
    wr8(0x00, loop ? 0x08 : 0x00);                     /* start, loop or one-shot          */
}

int main(void)
{
    int c, p, p6;

    gf1_init(&g);
    poke(0x12345, 0xA5);
    poke(0xFFFFF, 0x5A);
    CHECK(peek(0x12345) == 0xA5 && peek(0xFFFFF) == 0x5A && peek(0x12346) == 0, "DRAM ports");
    CHECK(gf1_mix_rate(&g) == 44100u, "14 voices: %u Hz", (unsigned)gf1_mix_rate(&g));

    square_voice(1000.0, 0xFFF0, 7, 1);
    gf1_render(&g, buf, RATE, RATE);
    c = crossings(0, RATE, 0);
    CHECK(c >= 990 && c <= 1010, "pitch at 14 voices: %d Hz, expected 1000", c);
    p = peak(RATE / 2, RATE / 2, 0);
    CHECK(p > 12000 && p < 14000, "peak at full volume, centre: %d", p);

    wr16(0x09, 0xEFF0);                                /* one exponent lower: -6 dB        */
    gf1_render(&g, buf, RATE / 4, RATE);
    p6 = peak(0, RATE / 4, 0);
    CHECK(p6 > p / 2 - p / 20 && p6 < p / 2 + p / 20, "volume -6 dB: %d vs %d", p6, p);

    wr8(0x0C, 0);                                      /* pan hard left                    */
    gf1_render(&g, buf, RATE / 4, RATE);
    CHECK(peak(0, RATE / 4, 1) == 0 && peak(0, RATE / 4, 0) > 0, "pan 0: right silent");
    wr8(0x0C, 15);
    gf1_render(&g, buf, RATE / 4, RATE);
    CHECK(peak(0, RATE / 4, 0) == 0 && peak(0, RATE / 4, 1) > 0, "pan 15: left silent");

    gf1_write(&g, GF1_P_REG, 0x0E);
    gf1_write(&g, GF1_P_DATAHI, 31);                   /* 32 voices                        */
    CHECK(gf1_mix_rate(&g) == 19293u, "32 voices: %u Hz", (unsigned)gf1_mix_rate(&g));
    square_voice(440.0, 0xFFF0, 7, 1);
    gf1_render(&g, buf, RATE, RATE);
    c = crossings(0, RATE, 0);
    CHECK(c >= 435 && c <= 445, "pitch at 32 voices: %d Hz, expected 440", c);

    /* one-shot: stops at the end, position = end, wave IRQ */
    gf1_init(&g);
    square_voice(1000.0, 0xFFF0, 7, 0);
    wr8(0x00, 0x20);                                   /* one-shot with wave IRQ           */
    gf1_render(&g, buf, 480, RATE);
    sel(0);
    CHECK(rd16(0x80) & 0x01, "one-shot stopped");
    CHECK((rd16(0x8A) << 7 | rd16(0x8B) >> 9) == 0x1020, "stopped at the end address");
    CHECK(gf1_read(&g, GF1_P_IRQSTAT) & GF1_IRQ_WAVE, "wave IRQ in the status");
    CHECK(gf1_irq_pending(&g), "IRQ line");
    gf1_write(&g, GF1_P_REG, 0x8F);
    CHECK(gf1_read(&g, GF1_P_DATAHI) == 0x60, "IRQ source: voice 0, wave (bit 7 low)");
    CHECK(!(gf1_read(&g, GF1_P_IRQSTAT) & GF1_IRQ_WAVE) && !gf1_irq_pending(&g),
          "reading the IRQ source clears it");

    /* timer 2: (256 - 193) * 320 us = 20.16 ms */
    gf1_init(&g);
    wr8(0x47, 193);
    wr8(0x45, GF1_IRQ_T2);
    gf1_write(&g, GF1_P_TSEL, 4);
    gf1_write(&g, GF1_P_TDATA, 2);
    gf1_render(&g, buf, 960, RATE);                    /* 20 ms                             */
    CHECK(!gf1_irq_pending(&g), "timer 2 IRQ after 20 ms");
    gf1_render(&g, buf, 48, RATE);                     /* 21 ms                             */
    CHECK(gf1_irq_pending(&g) && (gf1_read(&g, GF1_P_TSEL) & 0x20),
          "timer 2 IRQ and AdLib flag after 21 ms");
    wr8(0x45, 0);
    wr8(0x45, GF1_IRQ_T2);                             /* acknowledge: bit off and on      */
    CHECK(!gf1_irq_pending(&g), "acknowledge clears the IRQ");
    gf1_render(&g, buf, 960, RATE);
    CHECK(gf1_irq_pending(&g), "timer 2 runs on");

    /* volume ramp 0 -> 0xF0, fastest rate */
    gf1_init(&g);
    sel(0);
    wr16(0x09, 0x0000);
    wr8(0x07, 0x00);
    wr8(0x08, 0xF0);
    wr8(0x06, 0x3F);                                   /* every sample +63                  */
    wr8(0x0D, 0x00);                                   /* start, up                         */
    gf1_render(&g, buf, 100, RATE);
    CHECK(rd16(0x89) == 0xF000 && (rd16(0x8D) & 1), "ramp up to 0xF000 and stop: %04X",
          rd16(0x89));

    if (failures) {
        printf("test_gf1: %d FAILED\n", failures);
        return 1;
    }
    printf("test_gf1: all tests passed\n");
    return 0;
}
