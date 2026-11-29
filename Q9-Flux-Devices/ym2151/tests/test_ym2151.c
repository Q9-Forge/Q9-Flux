//-------------------------------------------------------------------------------------------------
// File:        test_ym2151.c
//
// Description: Unit tests for the YM2151 core: pitch from key code (and after resampling),
//              level from TL, panning, key-off release, attack time, timers A/B with flags and
//              IRQ, noise on channel 8, LFO amplitude modulation, MIDI note to key code.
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

#include "ym2151.h"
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

#define CHIP_RATE (YM2151_CLOCK_DEFAULT / 64u)

static ym2151_t chip;
static int16_t  buf[2u * 64000u];

/* Register offset of channel 'ch' operator: 0 = M1, 1 = M2, 2 = C1, 3 = C2 (register order). */
static uint8_t slot(unsigned ch, unsigned reg_op)
{
    return (uint8_t)(reg_op * 8u + ch);
}

/* Channel 'ch' as a plain sine: algorithm 7, only C2 audible (TL 0, MUL 1), fast envelopes. */
static void setup_sine(ym2151_t *c, unsigned ch, uint8_t kc, uint8_t pan)
{
    unsigned op;
    ym2151_write_reg(c, (uint8_t)(0x20 + ch), (uint8_t)(pan | 0x07));
    ym2151_write_reg(c, (uint8_t)(0x28 + ch), kc);
    ym2151_write_reg(c, (uint8_t)(0x30 + ch), 0);
    for (op = 0; op < 4; op++) {
        uint8_t s = slot(ch, op);
        ym2151_write_reg(c, (uint8_t)(0x40 + s), 0x01);           /* DT1 0, MUL 1              */
        ym2151_write_reg(c, (uint8_t)(0x60 + s), op == 3 ? 0 : 127);
        ym2151_write_reg(c, (uint8_t)(0x80 + s), 0x1F);           /* KS 0, AR 31               */
        ym2151_write_reg(c, (uint8_t)(0xA0 + s), 0x00);           /* D1R 0                     */
        ym2151_write_reg(c, (uint8_t)(0xC0 + s), 0x00);           /* DT2 0, D2R 0              */
        ym2151_write_reg(c, (uint8_t)(0xE0 + s), 0x0F);           /* D1L 0, RR 15              */
    }
}

static void key(ym2151_t *c, unsigned ch, int on)
{
    ym2151_write_reg(c, 0x08, (uint8_t)((on ? 0x78 : 0x00) | ch));
}

/* Rising zero crossings of channel k (0 = L, 1 = R) in n frames. */
static int crossings(const int16_t *b, uint32_t n, int k)
{
    int      count = 0;
    uint32_t i;
    for (i = 1; i < n; i++)
        if (b[(i - 1) * 2 + (uint32_t)k] < 0 && b[i * 2 + (uint32_t)k] >= 0)
            count++;
    return count;
}

static int peak(const int16_t *b, uint32_t from, uint32_t n, int k)
{
    int      p = 0;
    uint32_t i;
    for (i = from; i < from + n; i++) {
        int v = abs(b[i * 2 + (uint32_t)k]);
        if (v > p)
            p = v;
    }
    return p;
}

static void test_pitch(void)
{
    static const struct { uint8_t kc; double hz; } notes[] = {
        { 0x4A, 440.0 },        /* A4                                              */
        { 0x4E, 523.251 },      /* C5 (last note of OPM octave 4)                  */
        { 0x30, 138.591 },      /* C#3 (first note of OPM octave 3)                */
        { 0x6A, 1760.0 },       /* A6                                              */
    };
    unsigned i;
    for (i = 0; i < sizeof(notes) / sizeof(notes[0]); i++) {
        int n;
        ym2151_init(&chip, 0);
        setup_sine(&chip, 0, notes[i].kc, 0xC0);
        key(&chip, 0, 1);
        ym2151_generate(&chip, buf, CHIP_RATE);
        n = crossings(buf, CHIP_RATE, 0);
        CHECK(n >= notes[i].hz * 0.995 - 1 && n <= notes[i].hz * 1.005 + 1,
              "KC %02X: %d Hz, expected %.1f", notes[i].kc, n, notes[i].hz);
    }

    /* the same through the resampler at 48 kHz */
    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    key(&chip, 0, 1);
    ym2151_render(&chip, buf, 48000u, 48000u);
    {
        int n = crossings(buf, 48000u, 0);
        CHECK(n >= 437 && n <= 443, "render 48 kHz: %d Hz, expected 440", n);
    }

    /* key fraction: KF 32 = half a semitone up */
    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    ym2151_write_reg(&chip, 0x30, 32u << 2);
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, CHIP_RATE);
    {
        int n = crossings(buf, CHIP_RATE, 0);
        CHECK(n >= 450 && n <= 456, "KF 32: %d Hz, expected 452.9", n);
    }
}

static void test_level_and_pan(void)
{
    int p0, p8;

    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0x40);                 /* left only                       */
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, 4000);
    p0 = peak(buf, 1000, 3000, 0);
    CHECK(p0 >= 8000 && p0 <= 8191, "TL 0 peak %d, expected about 8168", p0);
    CHECK(peak(buf, 0, 4000, 1) == 0, "right channel not silent with pan = left");

    ym2151_write_reg(&chip, (uint8_t)(0x60 + slot(0, 3)), 8);   /* TL 8 = 6 dB              */
    ym2151_generate(&chip, buf, 4000);
    p8 = peak(buf, 1000, 3000, 0);
    CHECK(p8 >= p0 / 2 - p0 / 20 && p8 <= p0 / 2 + p0 / 20, "TL 8 peak %d, expected about %d",
          p8, p0 / 2);
}

static void test_envelope(void)
{
    int early;
    int late;

    /* key-off with RR 15: silent within 20 ms */
    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, 2000);
    key(&chip, 0, 0);
    ym2151_generate(&chip, buf, 2000);
    CHECK(peak(buf, 1118, 882, 0) == 0, "still sounding 20 ms after key-off: %d",
          peak(buf, 1118, 882, 0));

    /* slow attack (AR 8): quiet at first, full later */
    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    ym2151_write_reg(&chip, (uint8_t)(0x80 + slot(0, 3)), 8);
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, CHIP_RATE);
    early = peak(buf, 0, CHIP_RATE / 100, 0);         /* first 10 ms                     */
    late  = peak(buf, CHIP_RATE - CHIP_RATE / 10, CHIP_RATE / 10, 0);
    CHECK(early < late / 4 && late > 7000, "AR 8: first 10 ms peak %d, after 1 s %d", early, late);

    /* decay to sustain level D1L 2 (6 dB): settles near half */
    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    ym2151_write_reg(&chip, (uint8_t)(0xA0 + slot(0, 3)), 20);  /* D1R 20                   */
    ym2151_write_reg(&chip, (uint8_t)(0xE0 + slot(0, 3)), 0x2F); /* D1L 2, RR 15            */
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, CHIP_RATE);
    late = peak(buf, CHIP_RATE - CHIP_RATE / 10, CHIP_RATE / 10, 0);
    CHECK(late >= 3600 && late <= 4600, "D1L 2: sustain peak %d, expected about 4084", late);
}

static void test_timers(void)
{
    /* timer A: NA = 924 -> 100 chip samples */
    ym2151_init(&chip, 0);
    ym2151_write_reg(&chip, 0x10, 924 >> 2);
    ym2151_write_reg(&chip, 0x11, 924 & 3);
    ym2151_write_reg(&chip, 0x14, 0x05);              /* LOAD A + IRQEN A                */
    ym2151_generate(&chip, buf, 99);
    CHECK(ym2151_read(&chip, 0) == 0, "timer A flag after 99 samples");
    ym2151_generate(&chip, buf, 1);
    CHECK(ym2151_read(&chip, 1) == YM2151_STATUS_TIMER_A, "timer A flag after 100 samples: %02X",
          ym2151_read(&chip, 1));
    CHECK(ym2151_irq_pending(&chip), "no IRQ with timer A flag");
    ym2151_write_reg(&chip, 0x14, 0x15);              /* F-RESET A, keep running         */
    CHECK(!ym2151_irq_pending(&chip), "IRQ after F-RESET A");
    ym2151_generate(&chip, buf, 100);
    CHECK(ym2151_read(&chip, 0) == YM2151_STATUS_TIMER_A, "timer A did not run again");

    /* timer B: NB = 250 -> 16 * 6 = 96 chip samples */
    ym2151_init(&chip, 0);
    ym2151_write_reg(&chip, 0x12, 250);
    ym2151_write_reg(&chip, 0x14, 0x0A);              /* LOAD B + IRQEN B                */
    ym2151_generate(&chip, buf, 95);
    CHECK(ym2151_read(&chip, 0) == 0, "timer B flag after 95 samples");
    ym2151_generate(&chip, buf, 1);
    CHECK(ym2151_read(&chip, 0) == YM2151_STATUS_TIMER_B, "timer B flag after 96 samples");

    /* running without IRQEN: no flag */
    ym2151_init(&chip, 0);
    ym2151_write_reg(&chip, 0x10, 0xFF);
    ym2151_write_reg(&chip, 0x14, 0x01);
    ym2151_generate(&chip, buf, 50);
    CHECK(ym2151_read(&chip, 0) == 0, "timer A flag without IRQEN");
}

static void test_noise(void)
{
    uint32_t i;
    int pos = 0, neg = 0;

    ym2151_init(&chip, 0);
    setup_sine(&chip, 7, 0x4A, 0xC0);
    ym2151_write_reg(&chip, 0x0F, 0x80 | 0x10);       /* noise on, NFRQ 16               */
    key(&chip, 7, 1);
    ym2151_generate(&chip, buf, 4000);
    for (i = 1000; i < 4000; i++) {
        if (buf[i * 2] > 0)
            pos++;
        else if (buf[i * 2] < 0)
            neg++;
    }
    CHECK(pos > 500 && neg > 500, "noise signs: %d positive, %d negative", pos, neg);
    CHECK(crossings(buf, 4000, 0) > 100, "noise has too few zero crossings");
}

static void test_lfo_am(void)
{
    int lo = 32767, hi = 0;
    uint32_t t;

    ym2151_init(&chip, 0);
    setup_sine(&chip, 0, 0x4A, 0xC0);
    ym2151_write_reg(&chip, (uint8_t)(0xA0 + slot(0, 3)), 0x80); /* AMS-EN on C2           */
    ym2151_write_reg(&chip, 0x38, 0x03);              /* AMS 3                           */
    ym2151_write_reg(&chip, 0x18, 0xC0);              /* LFO about 3.4 Hz                */
    ym2151_write_reg(&chip, 0x19, 0x7F);              /* AMD 127                         */
    ym2151_write_reg(&chip, 0x1B, 0x02);              /* triangle                        */
    key(&chip, 0, 1);
    ym2151_generate(&chip, buf, CHIP_RATE);
    for (t = 0; t + 1000 <= CHIP_RATE; t += 1000) {
        int p = peak(buf, t, 1000, 0);
        if (p < lo)
            lo = p;
        if (p > hi)
            hi = p;
    }
    CHECK(hi > 6000 && lo < hi / 8, "LFO AM: peaks between %d and %d", lo, hi);
}

static void test_midi(void)
{
    CHECK(ym2151_midi_to_kc(69) == 0x4A, "MIDI 69 -> %02X", ym2151_midi_to_kc(69));
    CHECK(ym2151_midi_to_kc(61) == 0x40, "MIDI 61 -> %02X", ym2151_midi_to_kc(61));
    CHECK(ym2151_midi_to_kc(72) == 0x4E, "MIDI 72 -> %02X", ym2151_midi_to_kc(72));
    CHECK(ym2151_midi_to_kc(60) == 0x3E, "MIDI 60 -> %02X", ym2151_midi_to_kc(60));
    CHECK(ym2151_midi_to_kc(13) == 0x00, "MIDI 13 -> %02X", ym2151_midi_to_kc(13));
    CHECK(ym2151_midi_to_kc(108) == 0x7E, "MIDI 108 -> %02X", ym2151_midi_to_kc(108));
    CHECK(ym2151_midi_to_kc(12) == -1 && ym2151_midi_to_kc(109) == -1, "MIDI range");
}

int main(void)
{
    test_pitch();
    test_level_and_pan();
    test_envelope();
    test_timers();
    test_noise();
    test_lfo_am();
    test_midi();
    if (failures) {
        printf("test_ym2151: %d FAILED\n", failures);
        return 1;
    }
    printf("test_ym2151: all tests passed\n");
    return 0;
}
