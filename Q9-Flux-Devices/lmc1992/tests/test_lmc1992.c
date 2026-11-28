//-------------------------------------------------------------------------------------------------
// File:        test_lmc1992.c
//
// Description: Unit tests for the LMC1992-style tone control: reset state passes the signal
//              unchanged, register clamping, master and left/right volume in 2 dB steps, bass
//              boost/cut acts on 50 Hz but hardly on 8 kHz, treble the other way round.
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

#include "lmc1992.h"
#include <math.h>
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
#define N    RATE                                      /* 1 s                                 */

static lmc1992_t t;
static int16_t   buf[2u * N];

static void sine(double hz, int amp)
{
    uint32_t i;
    for (i = 0; i < N; i++) {
        int16_t v = (int16_t)(amp * sin(6.283185307179586 * hz * i / RATE));
        buf[i * 2] = v;
        buf[i * 2 + 1] = v;
    }
}

/* Peak of channel c in the second half (filters settled). */
static int peak(int c)
{
    int      p = 0;
    uint32_t i;
    for (i = N / 2; i < N; i++)
        if (abs(buf[i * 2 + (uint32_t)c]) > p)
            p = abs(buf[i * 2 + (uint32_t)c]);
    return p;
}

/* Gain in dB of a sine of 'hz' through the current settings. */
static double gain_db(double hz)
{
    sine(hz, 4000);
    lmc1992_process(&t, buf, N, RATE);
    return 20.0 * log10(peak(0) / 4000.0);
}

int main(void)
{
    uint32_t i;
    int      same = 1;
    double   g;

    lmc1992_init(&t);
    CHECK(lmc1992_read(&t, LMC1992_MASTER) == 40 && lmc1992_read(&t, LMC1992_BASS) == 6 &&
          lmc1992_read(&t, LMC1992_INPUT) == 0xFF, "reset values");
    sine(1000.0, 20000);
    {
        static int16_t ref[2u * N];
        for (i = 0; i < 2u * N; i++)
            ref[i] = buf[i];
        lmc1992_process(&t, buf, N, RATE);
        for (i = 0; i < 2u * N; i++)
            if (buf[i] != ref[i])
                same = 0;
    }
    CHECK(same, "reset state changes the signal");

    lmc1992_write(&t, LMC1992_MASTER, 99);
    CHECK(lmc1992_read(&t, LMC1992_MASTER) == 40, "master not clamped to 40");
    lmc1992_write(&t, LMC1992_BASS, 13);
    CHECK(lmc1992_read(&t, LMC1992_BASS) == 12, "bass not clamped to 12");

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_MASTER, 37);                /* -6 dB                          */
    g = gain_db(1000.0);
    CHECK(g > -6.5 && g < -5.5, "master -6 dB: %.2f dB", g);

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_LEFT, 15);                  /* left -10 dB                    */
    sine(1000.0, 4000);
    lmc1992_process(&t, buf, N, RATE);
    g = 20.0 * log10(peak(0) / 4000.0);
    CHECK(g > -10.5 && g < -9.5, "left -10 dB: %.2f dB", g);
    CHECK(peak(1) >= 3990, "right changed with left volume: %d", peak(1));

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_MASTER, 0);                 /* -80 dB                         */
    g = gain_db(1000.0);
    CHECK(g < -60.0, "master 0: %.2f dB, expected near silence", g);

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_BASS, 12);                  /* +12 dB                         */
    g = gain_db(40.0);
    CHECK(g > 8.0 && g < 12.5, "bass +12 at 40 Hz: %.2f dB", g);
    g = gain_db(8000.0);
    CHECK(g > -1.0 && g < 1.5, "bass +12 at 8 kHz: %.2f dB", g);

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_BASS, 0);                   /* -12 dB                         */
    g = gain_db(40.0);
    CHECK(g < -6.0, "bass -12 at 40 Hz: %.2f dB", g);

    lmc1992_init(&t);
    lmc1992_write(&t, LMC1992_TREBLE, 12);                /* +12 dB                         */
    g = gain_db(15000.0);
    CHECK(g > 7.0 && g < 12.5, "treble +12 at 15 kHz: %.2f dB", g);
    g = gain_db(60.0);
    CHECK(g > -1.0 && g < 1.0, "treble +12 at 60 Hz: %.2f dB", g);

    if (failures) {
        printf("test_lmc1992: %d FAILED\n", failures);
        return 1;
    }
    printf("test_lmc1992: all tests passed\n");
    return 0;
}
