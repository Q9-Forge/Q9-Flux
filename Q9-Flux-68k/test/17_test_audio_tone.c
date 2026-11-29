//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   17_test_audio_tone.c                                                           Ver. 0.10
// Owner:  AF
// Desc.:  Hoertest fuer die Host-Tonausgabe (audioout.h): spielt einen 440-Hz-Sinus fuer zwei
//         Sekunden ueber den Lautsprecher des Wirtsrechners. Der Ton wird wie spaeter von einem
//         Klanggeraet im Emulator-Takt nachgeschoben (alle 5 ms so viel, wie Platz ist).
//         Geprueft wird, dass das Wirtssystem alle Tonwerte abholt und waehrend des Tons nicht mit
//         Stille auffuellen musste; ob er zu hoeren war, sagt der Mensch davor.
//         Nicht Teil von "make test" (braucht Audiogeraet, macht Laerm): make test-audio-tone
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version                                                       │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#define _POSIX_C_SOURCE 200809L                       /* clock_gettime/nanosleep unter -std=c99  */
#include "../src/devices/audioout/audioout.h"
#include <math.h>
#include <stdio.h>
#include <time.h>

#define TONE_HZ      440.0
#define TONE_MS      2000u
#define TONE_LEVEL   8000.0                            /* ca. -12 dBFS, nicht zu laut             */
#define CHUNK_FRAMES 256u

static q9_audioout_t ao;                               /* 32 KB Ringpuffer: statisch, nicht Stack */

/* Eigene Zeitfunktionen statt q9_hal: hal_posix.c zieht den ganzen Board-Runner mit. */
static uint32_t ticks_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
}

int main(void)
{
    const double two_pi    = 6.283185307179586;
    uint32_t     total     = Q9_AUDIOOUT_RATE / 1000u * TONE_MS;
    uint32_t     made      = 0;
    uint32_t     silence0;
    uint32_t     silence_during;
    uint32_t     t0;
    int16_t      chunk[CHUNK_FRAMES * 2u];

    if (q9_audioout_open(&ao, Q9_AUDIOOUT_RATE) != 0) {
        printf("FAIL: keine Tonausgabe auf diesem Wirtssystem\n");
        return 1;
    }
    silence0 = ao.silence_frames;                      /* Vorlauf-Stille vor dem ersten Ton       */
    printf("Spiele %u ms Sinus %.0f Hz ...\n", TONE_MS, TONE_HZ);

    t0 = ticks_ms();
    while (made < total) {
        uint32_t space = q9_audioout_space(&ao);
        while (space > 0 && made < total) {
            uint32_t n = space < CHUNK_FRAMES ? space : CHUNK_FRAMES;
            uint32_t i;
            if (n > total - made)
                n = total - made;
            for (i = 0; i < n; i++) {
                /* sanft ein- und ausblenden (je 10 ms), sonst knackt es an den Enden */
                uint32_t k    = made + i;
                double   fade = 1.0;
                if (k < 480u)
                    fade = k / 480.0;
                else if (total - k < 480u)
                    fade = (total - k) / 480.0;
                {
                    int16_t v = (int16_t)(TONE_LEVEL * fade *
                                          sin(two_pi * TONE_HZ * k / Q9_AUDIOOUT_RATE));
                    chunk[i * 2u]      = v;
                    chunk[i * 2u + 1u] = v;
                }
            }
            n = q9_audioout_write(&ao, chunk, n);
            made  += n;
            space -= n;
        }
        if (made == total)
            break;
        if (ticks_ms() - t0 > TONE_MS * 3u) {
            printf("FAIL: Wirtssystem holt keine Tonwerte ab (%u von %u)\n", made, total);
            q9_audioout_close(&ao);
            return 1;
        }
        sleep_ms(5);
    }
    /* warten, bis alles abgeholt ist */
    while (q9_audioout_queued(&ao) > 0 && ticks_ms() - t0 < TONE_MS * 3u)
        sleep_ms(5);
    silence_during = ao.silence_frames - silence0;
    sleep_ms(50);                               /* letzte Wirtspuffer ausklingen lassen    */
    q9_audioout_close(&ao);

    printf("Frames erzeugt %u, abgeholt %u, Stille waehrend des Tons %u, Dauer %u ms\n",
           made, (unsigned)ao.rd, silence_during, (unsigned)(ticks_ms() - t0));
    if (ao.rd != total) {
        printf("FAIL: nicht alle Tonwerte abgeholt\n");
        return 1;
    }
    /* Am Schluss darf nur Stille nach dem Ton gezaehlt sein: der Rest des letzten, teilweise
       gefuellten Wirtspuffers und hoechstens ein weiterer, bevor diese Schleife es bemerkt. */
    if (silence_during > 2u * Q9_AUDIOOUT_BUF_FRAMES) {
        printf("FAIL: Ton hatte Luecken (%u Frames Stille)\n", silence_during);
        return 1;
    }
    printf("OK\n");
    return 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF 17_test_audio_tone.c                                                               Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
