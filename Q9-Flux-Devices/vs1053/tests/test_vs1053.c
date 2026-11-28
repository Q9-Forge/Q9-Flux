//-------------------------------------------------------------------------------------------------
// File:        test_vs1053.c
//
// Description: Unit tests for the VS1053b core: reset state, SDI buffer and DREQ, SM_CANCEL,
//              WAV playback (pitch after resampling, sample rate/header registers, decode time),
//              volume, MP3 playback of tests/data/sine440.mp3 (1 s, 440 Hz at 1/8 full scale,
//              64 kbit/s mono, made with ffmpeg/lame) fed like a host does it: 32 bytes per DREQ, then the
//              2052 fill bytes.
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

#include "vs1053.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

#define OUT_RATE 48000u

static vs1053_t chip;
static int16_t  out[2u * 2u * OUT_RATE];               /* up to 2 s                           */
static uint8_t  file[200000];

/* Feed 'len' bytes like a host: 32 bytes whenever DREQ is high, rendering 1 ms in between. */
static uint32_t play(const uint8_t *data, uint32_t len, int16_t *dst, uint32_t max_ms)
{
    uint32_t pos = 0;
    uint32_t ms;
    for (ms = 0; ms < max_ms; ms++) {
        while (pos < len && vs1053_dreq(&chip)) {
            uint32_t n = len - pos < 32u ? len - pos : 32u;
            pos += vs1053_sdi_write(&chip, data + pos, n);
        }
        vs1053_render(&chip, dst + ms * 48u * 2u, 48u, OUT_RATE);
    }
    return pos;
}

static int crossings(const int16_t *b, uint32_t from, uint32_t n)
{
    int      c = 0;
    uint32_t i;
    for (i = from + 1; i < from + n; i++)
        if (b[(i - 1) * 2] < 0 && b[i * 2] >= 0)
            c++;
    return c;
}

static int peak(const int16_t *b, uint32_t from, uint32_t n)
{
    int      p = 0;
    uint32_t i;
    for (i = from; i < from + n; i++)
        if (abs(b[i * 2]) > p)
            p = abs(b[i * 2]);
    return p;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFFu); put16(p + 2, v >> 16); }

/* RIFF WAV, 22050 Hz mono 16 bit, 'secs' seconds square wave of 22050/44 = 501.1 Hz, +-10000;
   with a LIST chunk before "data" that the chip has to skip. */
static uint32_t make_wav(uint8_t *w, unsigned secs)
{
    uint32_t n = 22050u * secs;
    uint32_t i;
    memcpy(w, "RIFF", 4);
    memcpy(w + 8, "WAVE", 4);
    memcpy(w + 12, "fmt ", 4);
    put32(w + 16, 16);
    put16(w + 20, 1);                                  /* PCM                                 */
    put16(w + 22, 1);                                  /* mono                                */
    put32(w + 24, 22050);
    put32(w + 28, 22050 * 2);
    put16(w + 32, 2);
    put16(w + 34, 16);
    memcpy(w + 36, "LIST", 4);
    put32(w + 40, 6);
    memcpy(w + 44, "INFOab", 6);
    memcpy(w + 50, "data", 4);
    put32(w + 54, n * 2u);
    for (i = 0; i < n; i++)
        put16(w + 58 + i * 2u, (i % 44u) < 22u ? 10000u : (unsigned)(uint16_t)-10000);
    put32(w + 4, 58u + n * 2u - 8u);
    return 58u + n * 2u;
}

static void test_reset_sdi(void)
{
    static uint8_t zero[3000];
    uint32_t n;

    vs1053_init(&chip);
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_MODE) == VS1053_SM_SDINEW, "MODE after reset");
    CHECK((vs1053_sci_read(&chip, VS1053_SCI_STATUS) & 0xF0u) == 0x40u, "STATUS version 4");
    CHECK(vs1053_dreq(&chip), "DREQ after reset");
    n = vs1053_sdi_write(&chip, zero, sizeof(zero));
    CHECK(n == VS1053_SDI_SIZE, "SDI accepted %u bytes, expected 2048", (unsigned)n);
    CHECK(!vs1053_dreq(&chip), "DREQ with a full buffer");
    vs1053_sci_write(&chip, VS1053_SCI_MODE, VS1053_SM_SDINEW | VS1053_SM_CANCEL);
    CHECK(vs1053_dreq(&chip) && chip.sdi_len == 0, "SM_CANCEL empties the buffer");
    CHECK(!(vs1053_sci_read(&chip, VS1053_SCI_MODE) & VS1053_SM_CANCEL), "SM_CANCEL clears itself");
    vs1053_sci_write(&chip, VS1053_SCI_VOL, 0x1234);
    vs1053_sci_write(&chip, VS1053_SCI_MODE, VS1053_SM_SDINEW | VS1053_SM_RESET);
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_VOL) == 0, "SM_RESET resets VOL");
}

static void test_wav(void)
{
    uint32_t len = make_wav(file, 1);
    uint32_t sent;
    int      c, p, p6;

    vs1053_init(&chip);
    sent = play(file, len, out, 1300);
    CHECK(sent == len, "WAV: only %u of %u bytes taken", (unsigned)sent, (unsigned)len);
    c = crossings(out, 4800, 38400);                   /* 0.1 .. 0.9 s                        */
    CHECK(c >= 396 && c <= 406, "WAV: %d crossings in 0.8 s, expected about 401", c);
    p = peak(out, 4800, 38400);
    CHECK(p >= 9500 && p <= 10000, "WAV: peak %d, expected 10000", p);
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_AUDATA) == 22050u, "WAV: AUDATA %04X",
          vs1053_sci_read(&chip, VS1053_SCI_AUDATA));
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_HDAT1) == 0x7665, "WAV: HDAT1 %04X",
          vs1053_sci_read(&chip, VS1053_SCI_HDAT1));
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_DECODE_TIME) == 1, "WAV: DECODE_TIME %u",
          vs1053_sci_read(&chip, VS1053_SCI_DECODE_TIME));
    CHECK(chip.format == VS1053_FMT_NONE, "WAV: stream ends with the data chunk");

    /* volume: 12 steps = 6 dB, 0xFE = silent */
    vs1053_init(&chip);
    vs1053_sci_write(&chip, VS1053_SCI_VOL, 0x0C0C);
    play(file, len, out, 500);
    p6 = peak(out, 4800, 14400);
    CHECK(p6 >= 4800 && p6 <= 5200, "VOL 0x0C: peak %d, expected about 5000", p6);
    vs1053_init(&chip);
    vs1053_sci_write(&chip, VS1053_SCI_VOL, 0xFEFE);
    play(file, len, out, 300);
    CHECK(peak(out, 0, 14400) == 0, "VOL 0xFE: not silent");
}

static void test_mp3(void)
{
    static const uint8_t fill[VS1053_FILL_BYTES];
    FILE    *f = fopen("tests/data/sine440.mp3", "rb");
    uint32_t len;
    uint32_t sent;
    int      c;

    if (!f) {
        CHECK(0, "tests/data/sine440.mp3 not found (run from the vs1053 directory)");
        return;
    }
    len = (uint32_t)fread(file, 1, sizeof(file) - VS1053_FILL_BYTES, f);
    fclose(f);
    memcpy(file + len, fill, sizeof(fill));            /* end of file: 2052 fill bytes        */

    vs1053_init(&chip);
    sent = play(file, len + VS1053_FILL_BYTES, out, 1400);
    CHECK(sent == len + VS1053_FILL_BYTES, "MP3: only %u of %u bytes taken", (unsigned)sent,
          (unsigned)(len + VS1053_FILL_BYTES));
    c = crossings(out, 9600, 28800);                   /* 0.2 .. 0.8 s                        */
    CHECK(c >= 260 && c <= 268, "MP3: %d crossings in 0.6 s, expected 264", c);
    /* ffmpeg's sine source has amplitude 1/8 (4096) */
    CHECK(peak(out, 9600, 28800) >= 3500 && peak(out, 9600, 28800) <= 4500,
          "MP3: peak %d, expected about 4096", peak(out, 9600, 28800));
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_HDAT1) == 0xFFFB, "MP3: HDAT1 %04X",
          vs1053_sci_read(&chip, VS1053_SCI_HDAT1));
    CHECK(vs1053_sci_read(&chip, VS1053_SCI_AUDATA) == 0xAC44, "MP3: AUDATA %04X",
          vs1053_sci_read(&chip, VS1053_SCI_AUDATA));
    CHECK(chip.decoded >= 44100u, "MP3: only %u frames decoded", (unsigned)chip.decoded);
}

int main(void)
{
    test_reset_sdi();
    test_wav();
    test_mp3();
    if (failures) {
        printf("test_vs1053: %d FAILED\n", failures);
        return 1;
    }
    printf("test_vs1053: all tests passed\n");
    return 0;
}
