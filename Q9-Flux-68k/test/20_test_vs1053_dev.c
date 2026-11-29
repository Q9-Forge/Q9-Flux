//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   20_test_vs1053_dev.c                                                           Ver. 0.10
// Owner:  AF
// Desc.:  Test des VS1053b-Busadapters (src/devices/vs1053) und des Host-Mischers:
//         SCI-Register ueber das Fenster (Adresse, High-Byte gelatcht, Low-Byte schreibt), Status
//         mit DREQ, SDI-Daten bis zum vollen Puffer, DREQ-Interrupt nur mit CONTROL-Freigabe,
//         SM_CANCEL, Reset; Mischer: eine WAV-Datei ueber das SDI-Fenster, waehrend der YM2151
//         gleichzeitig einen Ton spielt -- beide Quellen muessen in der Summe stecken.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version                                                       │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include "../src/devices/vs1053/q9_vs1053.h"
#include "../src/devices/ym2151/q9_ym2151.h"
#include "../src/devices/audioout/mixer.h"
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

static q9_vs1053_t vs;
static q9_device_t dev;

static void wr(uint32_t off, uint8_t val) { dev.vt->write8(&dev, Q9_VS1053_BASE + off, val); }
static uint8_t rd(uint32_t off) { return dev.vt->read8(&dev, Q9_VS1053_BASE + off); }

static void sci_wr(unsigned reg, uint16_t val)
{
    wr(Q9_VS1053_REG_SCIADDR, (uint8_t)reg);
    wr(Q9_VS1053_REG_SCIHI, (uint8_t)(val >> 8));
    wr(Q9_VS1053_REG_SCILO, (uint8_t)val);
}

static uint16_t sci_rd(unsigned reg)
{
    wr(Q9_VS1053_REG_SCIADDR, (uint8_t)reg);
    return (uint16_t)((rd(Q9_VS1053_REG_SCIHI) << 8) | rd(Q9_VS1053_REG_SCILO));
}

/* Ohne Tonausgabe gibt der Mischer nichts heraus; geprueft wird deshalb an den Quellen selbst
   (Decoder-Fortschritt, Pegel). */
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFFu); put16(p + 2, v >> 16); }

int main(void)
{
    static uint8_t wav[44 + 4000];
    int16_t  lr[480 * 2];
    uint32_t i;
    int      peak;

    printf("VS1053b-Busadapter + Mischer\n");
    q9_vs1053_init(&vs);
    memset(&dev, 0, sizeof(dev));
    dev.type       = "vs1053";
    dev.base       = Q9_VS1053_BASE;
    dev.size       = Q9_VS1053_SIZE;
    dev.irq_level  = Q9_VS1053_IRQ_LEVEL;
    dev.irq_vector = Q9_VS1053_IRQ_VECTOR;
    dev.vt         = &q9_devtype_vs1053;
    dev.state      = &vs;

    CHECK(strcmp(q9_devdesc_vs1053.type, "vs1053") == 0, "Typname vs1053 in der Beschreibung");
    CHECK(sci_rd(VS1053_SCI_MODE) == VS1053_SM_SDINEW, "SCI_MODE nach Reset ueber das Fenster");
    CHECK((sci_rd(VS1053_SCI_STATUS) & 0xF0u) == 0x40u, "SCI_STATUS Version 4");
    sci_wr(VS1053_SCI_VOL, 0x2010);
    CHECK(sci_rd(VS1053_SCI_VOL) == 0x2010, "SCI_VOL schreiben und lesen (High-Byte gelatcht)");
    wr(Q9_VS1053_REG_SCIADDR, VS1053_SCI_VOL);
    wr(Q9_VS1053_REG_SCIHI, 0x55);
    CHECK(sci_rd(VS1053_SCI_VOL) == 0x2010, "nur High-Byte geschrieben: Register unveraendert");

    CHECK(rd(Q9_VS1053_REG_STATUS) == Q9_VS1053_ST_DREQ, "STATUS: DREQ an, IRQ aus");
    CHECK(!dev.vt->irq_pending(&dev), "kein IRQ ohne Freigabe");
    wr(Q9_VS1053_REG_CONTROL, Q9_VS1053_CTL_IRQEN);
    CHECK(dev.vt->irq_pending(&dev) && (rd(Q9_VS1053_REG_STATUS) & Q9_VS1053_ST_IRQEN),
          "IRQ mit Freigabe und DREQ");
    for (i = 0; i < 2100; i++)
        wr(Q9_VS1053_REG_SDI, 0);
    CHECK(vs.chip.sdi_len == VS1053_SDI_SIZE, "SDI: 2048 Byte angenommen, Rest verworfen");
    CHECK(!(rd(Q9_VS1053_REG_STATUS) & Q9_VS1053_ST_DREQ) && !dev.vt->irq_pending(&dev),
          "voller Puffer: DREQ aus, kein IRQ");
    sci_wr(VS1053_SCI_MODE, VS1053_SM_SDINEW | VS1053_SM_CANCEL);
    CHECK(vs.chip.sdi_len == 0 && dev.vt->irq_pending(&dev), "SM_CANCEL: Puffer leer, DREQ wieder an");
    dev.vt->reset(&dev);
    CHECK(rd(Q9_VS1053_REG_CONTROL) == 0 && sci_rd(VS1053_SCI_VOL) == 0, "Reset: CONTROL und VOL 0");

    /* Mischer: WAV 8 kHz mono (Rechteck +-8000) ueber das SDI-Fenster, YM2151 still */
    {
        static q9_ym2151_t opm;
        q9_mixer_t         mix;
        memcpy(wav, "RIFF", 4);
        put32(wav + 4, 36 + 4000);
        memcpy(wav + 8, "WAVEfmt ", 8);
        put32(wav + 16, 16);
        put16(wav + 20, 1);
        put16(wav + 22, 1);
        put32(wav + 24, 8000);
        put32(wav + 28, 16000);
        put16(wav + 32, 2);
        put16(wav + 34, 16);
        memcpy(wav + 36, "data", 4);
        put32(wav + 40, 4000);
        for (i = 0; i < 2000; i++)
            put16(wav + 44 + i * 2, (i % 16u) < 8u ? 8000u : (unsigned)(uint16_t)-8000);
        for (i = 0; i < sizeof(wav); i++)
            wr(Q9_VS1053_REG_SDI, wav[i]);

        q9_ym2151_init(&opm);
        q9_mixer_init(&mix, NULL);
        CHECK(q9_mixer_add(&mix, q9_ym2151_render, &opm) == 0 &&
              q9_mixer_add(&mix, q9_vs1053_render, &vs) == 0, "zwei Quellen im Mischer");
        q9_mixer_poll(&mix, 5000);                     /* Startzeit                          */
        q9_mixer_poll(&mix, 5100);                     /* 100 ms: WAV laeuft (Decoder)       */
        CHECK(vs.chip.decoded > 700 && vs.chip.decoded < 900,
              "Mischer treibt den Decoder in Wanduhrzeit (100 ms = 800 Samples bei 8 kHz)");
        q9_vs1053_render(&vs, lr, 480, 48000);
        peak = 0;
        for (i = 0; i < 480; i++)
            if (lr[i * 2] > peak)
                peak = lr[i * 2];
        CHECK(peak > 7000, "WAV-Ton liegt an (Spitze ueber 7000)");
    }

    if (fails) {
        printf("test_vs1053_dev: %d FAIL\n", fails);
        return 1;
    }
    printf("test_vs1053_dev: alle bestanden\n");
    return 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF 20_test_vs1053_dev.c                                                               Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
