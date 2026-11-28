//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   19_test_ym2151_dev.c                                                           Ver. 0.20
// Owner:  AF
// Desc.:  Test des YM2151-Busadapters (src/devices/ym2151): Registerzugriff ueber das
//         Adressfenster (gerade Adresse = Adressregister, ungerade = Datenregister, gespiegelt im
//         ganzen 256-Byte-Slot), Status lesen, Timer A in Wanduhrzeit ueber den Host-Mischer
//         (q9_mixer_poll), IRQ-Leitung bis F-RESET, Reset, Begrenzung des Nachholens nach langem
//         Halt. Ohne Tonausgabe.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version                                                       │ Ada
// 26-11-28│ 0.20 │ Zeit ueber den Host-Mischer statt ueber poll() des Adapters              │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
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

static q9_ym2151_t opm;
static q9_mixer_t  mix;
static q9_device_t dev;

static void wr(uint32_t off, uint8_t val)
{
    dev.vt->write8(&dev, Q9_YM2151_BASE + off, val);
}

static uint8_t rd(uint32_t off)
{
    return dev.vt->read8(&dev, Q9_YM2151_BASE + off);
}

int main(void)
{
    printf("YM2151-Busadapter\n");
    q9_ym2151_init(&opm);
    q9_mixer_init(&mix, NULL);
    q9_mixer_add(&mix, q9_ym2151_render, &opm);
    memset(&dev, 0, sizeof(dev));
    dev.type       = "ym2151";
    dev.name       = "opm0";
    dev.base       = Q9_YM2151_BASE;
    dev.size       = Q9_YM2151_SIZE;
    dev.irq_level  = Q9_YM2151_IRQ_LEVEL;
    dev.irq_vector = Q9_YM2151_IRQ_VECTOR;
    dev.vt         = &q9_devtype_ym2151;
    dev.state      = &opm;

    CHECK(strcmp(q9_devdesc_ym2151.type, "ym2151") == 0, "Typname ym2151 in der Beschreibung");

    /* Timer A auf 559 Chip-Samples (ca. 10 ms): NA = 465 = 116 * 4 + 1 */
    wr(0x00, 0x10);
    wr(0x01, 116);
    wr(0x40, 0x11);                                    /* gespiegelt: gerade = Adresse            */
    wr(0x41, 1);                                       /*             ungerade = Daten            */
    CHECK(opm.chip.regs[0x10] == 116 && opm.chip.regs[0x11] == 1, "Register ueber Fenster und Spiegel");
    wr(0xFE, 0x14);
    wr(0xFF, 0x05);                                    /* LOAD A + IRQEN A                        */

    q9_mixer_poll(&mix, 1000);                          /* erster Aufruf: nur Startzeit merken     */
    q9_mixer_poll(&mix, 1005);
    CHECK(!dev.vt->irq_pending(&dev) && rd(0x00) == 0, "nach 5 ms noch kein Timer-A-Flag");
    q9_mixer_poll(&mix, 1011);
    CHECK(dev.vt->irq_pending(&dev), "nach 11 ms IRQ angefordert");
    CHECK(rd(0x00) == YM2151_STATUS_TIMER_A && rd(0x81) == YM2151_STATUS_TIMER_A,
          "Status an gerader und ungerader Adresse: Timer A");
    q9_mixer_poll(&mix, 1015);
    CHECK(dev.vt->irq_pending(&dev), "IRQ bleibt an, bis der Treiber das Flag loescht");
    wr(0x00, 0x14);
    wr(0x01, 0x15);                                    /* F-RESET A, Timer laeuft weiter          */
    CHECK(!dev.vt->irq_pending(&dev) && rd(0x00) == 0, "F-RESET A loescht Flag und IRQ");
    q9_mixer_poll(&mix, 1026);
    CHECK(dev.vt->irq_pending(&dev), "Timer A laeuft weiter und meldet sich wieder");

    dev.vt->reset(&dev);
    CHECK(!dev.vt->irq_pending(&dev) && opm.chip.regs[0x14] == 0, "Reset: Timer aus, kein IRQ");

    /* langer Halt (Debugger): nur Q9_YM2151_MAX_CATCHUP_MS werden nachgeholt */
    wr(0x00, 0x12);
    wr(0x01, 0);                                       /* Timer B: 16 * 256 Samples = 73 ms       */
    wr(0x00, 0x14);
    wr(0x01, 0x0A);
    q9_mixer_poll(&mix, 1026 + 3600000u);
    CHECK(mix.last_ms == 1026 + 3600000u, "Zeit nach langem Halt uebernommen");
    CHECK(dev.vt->irq_pending(&dev), "Timer B nach 100 ms nachgeholter Zeit abgelaufen");

    if (fails) {
        printf("test_ym2151_dev: %d FAIL\n", fails);
        return 1;
    }
    printf("test_ym2151_dev: alle bestanden\n");
    return 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF 19_test_ym2151_dev.c                                                               Ver. 0.20
//────────────────────────────────────────────────────────────────────────────────────────────────
