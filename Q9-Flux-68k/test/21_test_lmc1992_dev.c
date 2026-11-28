//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   21_test_lmc1992_dev.c                                                          Ver. 0.10
// Owner:  AF
// Desc.:  Test des Klangregler-Busadapters (src/devices/lmc1992) am Host-Mischer: Register ueber
//         das Fenster (mit Begrenzung und Spiegelung), Quellenwahl als Maske des Mischers, Master-
//         Lautstaerke auf der Summe (als Nachbearbeiter), Reset. Zwei Testquellen liefern
//         Gleichspannung 1000 bzw. 2000, damit die Summe leicht nachzurechnen ist.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version                                                       │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include "../src/devices/lmc1992/q9_lmc1992.h"
#include <stdio.h>
#include <string.h>

static int fails;

#define CHECK(cond, msg)                                                                      \
    do {                                                                                      \
        if (cond) {                                                                           \
            printf("    OK   %s\n", msg);                                                     \
        } else {                                                                              \
            printf("    FAIL %s\n", msg);                                                     \
            fails++;                                                                          \
        }                                                                                     \
    } while (0)

static q9_lmc1992_t tone;
static q9_mixer_t   mix;
static q9_device_t  dev;
static int16_t      last;                              /* letzter Summenwert (links)          */

static void wr(uint32_t off, uint8_t val) { dev.vt->write8(&dev, Q9_LMC1992_BASE + off, val); }
static uint8_t rd(uint32_t off) { return dev.vt->read8(&dev, Q9_LMC1992_BASE + off); }

static void src_dc(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    int16_t  v = (int16_t)(intptr_t)state;
    uint32_t i;
    (void)rate;
    for (i = 0; i < frames * 2u; i++)
        lr[i] = v;
}

/* Nachbearbeiter-Kette: erst der Klangregler, dann Wert merken. */
static void probe(void *state, int16_t *lr, uint32_t frames, uint32_t rate)
{
    lmc1992_process(&((q9_lmc1992_t *)state)->chip, lr, frames, rate);
    last = lr[(frames - 1u) * 2u];
}

static int16_t sum_after_ms(uint32_t now)
{
    q9_mixer_poll(&mix, now);
    return last;
}

int main(void)
{
    printf("Klangregler-Busadapter am Mischer\n");
    q9_mixer_init(&mix, NULL);
    q9_mixer_add(&mix, src_dc, (void *)(intptr_t)1000);
    q9_mixer_add(&mix, src_dc, (void *)(intptr_t)2000);
    q9_lmc1992_init(&tone, &mix);
    q9_mixer_set_post(&mix, probe, &tone);              /* wie der Adapter, plus Messpunkt */
    memset(&dev, 0, sizeof(dev));
    dev.base  = Q9_LMC1992_BASE;
    dev.size  = Q9_LMC1992_SIZE;
    dev.vt    = &q9_devtype_lmc1992;
    dev.state = &tone;

    CHECK(strcmp(q9_devdesc_lmc1992.type, "lmc1992") == 0, "Typname lmc1992 in der Beschreibung");
    CHECK(rd(0) == 40 && rd(1) == 20 && rd(2) == 20 && rd(3) == 6 && rd(4) == 6 && rd(5) == 0xFF,
          "Reset: 0 dB, linear, alle Quellen");
    q9_mixer_poll(&mix, 100);                           /* Startzeit                            */
    CHECK(sum_after_ms(110) == 3000, "Summe beider Quellen unveraendert (3000)");

    wr(5, 0x02);
    CHECK(mix.src_mask == 0x02 && sum_after_ms(120) == 2000, "Quellenwahl: nur Quelle 1 (2000)");
    wr(5 + 8, 0x01);
    CHECK(rd(5) == 0x01 && sum_after_ms(130) == 1000, "gespiegelte Adresse: nur Quelle 0 (1000)");
    wr(5, 0xFF);

    wr(0, 37);                                          /* Master -6 dB                         */
    {
        int16_t v = sum_after_ms(140);
        CHECK(v > 1480 && v < 1530, "Master -6 dB halbiert die Summe");
    }
    wr(0, 200);
    CHECK(rd(0) == 40, "Master auf 40 begrenzt");

    dev.vt->reset(&dev);
    CHECK(rd(0) == 40 && rd(5) == 0xFF && mix.src_mask == 0xFF, "Reset stellt alles zurueck");

    if (fails) {
        printf("test_lmc1992_dev: %d FAIL\n", fails);
        return 1;
    }
    printf("test_lmc1992_dev: alle bestanden\n");
    return 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF 21_test_lmc1992_dev.c                                                              Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
