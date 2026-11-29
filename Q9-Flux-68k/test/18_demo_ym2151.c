//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   18_demo_ym2151.c                                                               Ver. 0.20
// Owner:  AF
// Desc.:  Hoerdemo fuer den YM2151-Kern (Q9-Flux-Devices/ym2151) ueber die Host-Tonausgabe
//         (audioout.h), noch ohne Emulator: das Programm schreibt die Chipregister selbst, wie es
//         spaeter ein OS-9-Treiber tut.
//           Teil 1: kurzes eigenes Stueck (Am-F-C-G) mit FM-Bass, Orgel-Akkorden, Lead mit
//                   Vibrato, Bassdrum (Tonhoehen-Sweep) und Rausch-Schlagzeug auf Kanal 8.
//           Teil 2: typische Spiel-Effekte: Laser, Sprung, Muenze, Power-up, Explosion.
//         Nicht Teil von "make test": make demo-ym2151
//         Mit "--wav <datei>" statt Lautsprecher in eine WAV-Datei (48 kHz, 16 Bit, Stereo).
//         Mit "--vgm <datei>" statt Lautsprecher als VGM-Datei (v1.51, nur YM2151): alle
//         Registerschreibzugriffe mit Wartezeiten -- spielbar mit opmplay unter OS-9.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version                                                       │ Ada
// 26-11-28│ 0.20 │ --vgm: Aufzeichnung als VGM-Datei fuer den OS-9-Player opmplay         │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#define _POSIX_C_SOURCE 200809L
#include "../src/devices/audioout/audioout.h"
#include "../../Q9-Flux-Devices/ym2151/src/ym2151.h"
#include <stdio.h>
#include <time.h>

#define STEP_MS 120                                    /* Sechzehntel bei 125 bpm                 */

static q9_audioout_t ao;
static ym2151_t      opm;
static FILE         *wav;                              /* != NULL: in WAV-Datei statt Lautsprecher */
static uint32_t      wav_frames;
static FILE         *vgm;                              /* != NULL: als VGM-Datei aufzeichnen      */
static uint32_t      vgm_samples;                      /* geschriebene Wartezeit (44,1 kHz)       */
static uint32_t      vgm_pending;                      /* noch nicht geschriebene Wartezeit       */
static uint32_t      vgm_acc;                          /* Zehntel-Samples: 1 ms = 44,1 Samples    */

//────────────────────────────────────────────────────────────────────────────────────────────────
// VGM-Aufzeichnung: Befehl 0x54 aa dd = YM2151-Register, 0x61 nn nn = warten (Samples bei
// 44,1 kHz, little-endian), 0x66 = Ende. Wartezeiten werden gesammelt und erst vor dem naechsten
// Registerzugriff geschrieben.
//────────────────────────────────────────────────────────────────────────────────────────────────
static void vgm_flush_wait(void)
{
    while (vgm_pending > 0) {
        uint32_t n = vgm_pending > 65535u ? 65535u : vgm_pending;
        fputc(0x61, vgm);
        fputc((int)(n & 0xFFu), vgm);
        fputc((int)(n >> 8), vgm);
        vgm_samples += n;
        vgm_pending -= n;
    }
}

static void vgm_put32(uint8_t *h, unsigned off, uint32_t v)
{
    h[off]     = (uint8_t)v;
    h[off + 1] = (uint8_t)(v >> 8);
    h[off + 2] = (uint8_t)(v >> 16);
    h[off + 3] = (uint8_t)(v >> 24);
}

static void vgm_header(void)
{
    uint8_t h[0x40] = { 'V', 'g', 'm', ' ' };
    long    size;

    fseek(vgm, 0, SEEK_END);
    size = ftell(vgm);
    vgm_put32(h, 0x04, (uint32_t)size - 4u);           /* EOF-Offset                              */
    vgm_put32(h, 0x08, 0x151);                         /* Version 1.51                            */
    vgm_put32(h, 0x18, vgm_samples);                   /* Gesamtdauer in Samples                  */
    vgm_put32(h, 0x30, YM2151_CLOCK_DEFAULT);          /* YM2151-Takt                             */
    vgm_put32(h, 0x34, 0x40 - 0x34);                   /* Daten ab 0x40                           */
    fseek(vgm, 0, SEEK_SET);
    fwrite(h, sizeof(h), 1, vgm);
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Klangfarben: je Operator in Kanalreihenfolge M1, C1, M2, C2 die Registerwerte
// 0x40 DT1/MUL, 0x60 TL, 0x80 KS/AR, 0xA0 AMS-EN/D1R, 0xC0 DT2/D2R, 0xE0 D1L/RR.
//────────────────────────────────────────────────────────────────────────────────────────────────
typedef struct { uint8_t dt1_mul, tl, ks_ar, ams_d1r, dt2_d2r, d1l_rr; } op_patch_t;
typedef struct { uint8_t fb_con; uint8_t pms_ams; op_patch_t op[4]; } patch_t;

static const patch_t p_bass = { (5 << 3) | 4, 0x00, {
    { 0x01, 24, 0x1F, 12, 0, 0xFF },                   /* M1: Anschlag hell, klingt schnell ab    */
    { 0x01,  6, 0x1F,  6, 2, 0x4A },                   /* C1                                      */
    { 0x02, 34, 0x1F, 14, 0, 0xFF },                   /* M2                                      */
    { 0x11, 14, 0x1F,  6, 2, 0x4A } } };               /* C2, leicht verstimmt                    */

static const patch_t p_lead = { (6 << 3) | 4, 0x40, {  /* PMS 4: Vibrato ueber den LFO           */
    { 0x01, 22, 0x1F, 2, 0, 0x18 },
    { 0x01, 10, 0x1A, 4, 1, 0x27 },
    { 0x31, 26, 0x1F, 2, 0, 0x18 },                    /* zweites Paar verstimmt: Chorus          */
    { 0x71, 12, 0x1A, 4, 1, 0x27 } } };

static const patch_t p_organ = { 0x07, 0x00, {         /* Algorithmus 7: vier Traeger addiert     */
    { 0x01, 28, 0x0E, 0, 0, 0x05 },
    { 0x02, 36, 0x0E, 0, 0, 0x05 },
    { 0x21, 30, 0x0C, 0, 0, 0x05 },
    { 0x04, 44, 0x0E, 0, 0, 0x05 } } };

static const patch_t p_kick = { 0x07, 0x00, {          /* nur C2 als Sinus                        */
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01,   4, 0x1F, 14, 10, 0x4C } } };

static const patch_t p_noise = { 0x07, 0x00, {         /* Kanal 8: C2 traegt das Rauschen         */
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01,   0, 0x1F, 18, 0, 0xFF } } };

static const patch_t p_laser = { (3 << 3) | 4, 0x00, {
    { 0x03, 15, 0x1F, 0, 0, 0x0F },
    { 0x01,  4, 0x1F, 0, 0, 0x0F },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF } } };

static const patch_t p_bell = { (2 << 3) | 4, 0x00, {
    { 0x07, 28, 0x1F, 10, 0, 0xF8 },
    { 0x02,  4, 0x1F,  6, 4, 0xF8 },
    { 0x0B, 40, 0x1F, 12, 0, 0xF8 },
    { 0x04, 18, 0x1F,  8, 4, 0xF8 } } };

static const patch_t p_rumble = { (7 << 3) | 4, 0x00, { /* Feedback 7: rauer, tiefer Ton      */
    { 0x01,   8, 0x1F, 0, 0, 0x0F },
    { 0x01,   0, 0x1F, 4, 4, 0x26 },
    { 0x01, 127, 0x1F, 0, 0, 0xFF },
    { 0x01, 127, 0x1F, 0, 0, 0xFF } } };

static void w(uint8_t reg, uint8_t val)
{
    if (vgm) {
        vgm_flush_wait();
        fputc(0x54, vgm);
        fputc(reg, vgm);
        fputc(val, vgm);
    }
    ym2151_write_reg(&opm, reg, val);
}

static void set_patch(unsigned ch, const patch_t *p)
{
    static const uint8_t reg_block[4] = { 0, 2, 1, 3 }; /* M1 C1 M2 C2 -> Registerbloecke       */
    unsigned op;
    w((uint8_t)(0x20 + ch), (uint8_t)(0xC0 | p->fb_con)); /* links + rechts                     */
    w((uint8_t)(0x38 + ch), p->pms_ams);
    for (op = 0; op < 4; op++) {
        uint8_t s = (uint8_t)(reg_block[op] * 8u + ch);
        w((uint8_t)(0x40 + s), p->op[op].dt1_mul);
        w((uint8_t)(0x60 + s), p->op[op].tl);
        w((uint8_t)(0x80 + s), p->op[op].ks_ar);
        w((uint8_t)(0xA0 + s), p->op[op].ams_d1r);
        w((uint8_t)(0xC0 + s), p->op[op].dt2_d2r);
        w((uint8_t)(0xE0 + s), p->op[op].d1l_rr);
    }
}

/* Tonhoehe in 1/64 Halbton (MIDI * 64 + Bruchteil): Keycode + Keyfraction. */
static void set_pitch64(unsigned ch, int midi64)
{
    int kc = ym2151_midi_to_kc(midi64 / 64);
    if (kc < 0)
        return;
    w((uint8_t)(0x28 + ch), (uint8_t)kc);
    w((uint8_t)(0x30 + ch), (uint8_t)((midi64 % 64) << 2));
}

static void note_on(unsigned ch, int midi)
{
    set_pitch64(ch, midi * 64);
    w(0x08, (uint8_t)ch);                              /* erst aus: neu anschlagen               */
    w(0x08, (uint8_t)(0x78 | ch));
}

static void note_off(unsigned ch)
{
    w(0x08, (uint8_t)ch);
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Ausgabe: je Millisekunde 48 Frames rechnen und in den Ringpuffer legen; ist er voll, warten.
// Zwischen den Millisekunden laufen die "Sweeps" (Bassdrum, Laser, Explosion).
//────────────────────────────────────────────────────────────────────────────────────────────────
static void sleep_ms(unsigned ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
}

static int kick_ms = -1;                               /* laufender Bassdrum-Sweep               */

static void tick_sweeps(void)
{
    if (kick_ms >= 0) {
        set_pitch64(6, 52 * 64 - kick_ms * 40);        /* E3 abwaerts, gut 2 Halbtoene je 3 ms   */
        if (++kick_ms > 45)
            kick_ms = -1;
    }
}

static void play_ms(unsigned ms)
{
    int16_t  chunk[48 * 2];
    unsigned i;
    for (i = 0; i < ms; i++) {
        tick_sweeps();
        if (vgm) {                                     /* nur die Zeit zaehlt, kein Ton         */
            vgm_acc     += 441;
            vgm_pending += vgm_acc / 10;
            vgm_acc     %= 10;
            continue;
        }
        ym2151_render(&opm, chunk, 48, Q9_AUDIOOUT_RATE);
        if (wav) {
            fwrite(chunk, sizeof(chunk), 1, wav);      /* Wirt little-endian wie WAV              */
            wav_frames += 48;
            continue;
        }
        while (q9_audioout_space(&ao) < 48)
            sleep_ms(2);
        q9_audioout_write(&ao, chunk, 48);
    }
}

static void kick(void)
{
    note_on(6, 52);
    kick_ms = 0;
}

static void noise_hit(uint8_t nfrq, uint8_t d1r, uint8_t tl)
{
    w(0x0F, (uint8_t)(0x80 | nfrq));
    w(0x60 + 24 + 7, tl);                              /* C2 von Kanal 8                         */
    w(0xA0 + 24 + 7, d1r);
    w(0x08, 7);
    w(0x08, 0x40 | 7);                                 /* nur C2 anschlagen                       */
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Teil 1: Musik
//────────────────────────────────────────────────────────────────────────────────────────────────
static const int bass_root[4] = { 45, 41, 48, 43 };   /* A2 F2 C3 G2                            */
static const int chords[5][3] = {
    { 57, 60, 64 }, { 57, 60, 65 }, { 55, 60, 64 }, { 55, 59, 62 }, { 57, 60, 64 } };
/* Melodie: Note = anschlagen, -1 = loslassen, 0 = weiterklingen */
static const int lead[5][16] = {
    { 76, 0, 0, -1, 74, 0, 72, 0, 69, 0, 0, -1, 72, 0, 74, 0 },
    { 72, 0, 0, -1, 69, 0, 65, 0, 69, 0, 0, -1, 72, 0, 0, 0 },
    { 76, 0, 0, -1, 79, 0, 76, 0, 72, 0, 0, -1, 74, 0, 76, 0 },
    { 74, 0, 0, 0, 0, 0, -1, 0, 71, 0, 0, -1, 67, 0, 0, 0 },
    { 69, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1 } };

static void play_bar(int bar, int with_lead, int last)
{
    int c = last ? 4 : bar;
    int s;
    for (s = 0; s < 16; s++) {
        if (s == 0) {
            int v;
            for (v = 0; v < 3; v++)
                note_on((unsigned)(1 + v), chords[c][v]);
        }
        if (!last && (s % 2) == 0)
            note_on(0, bass_root[bar] + ((s % 4) == 2 ? 12 : 0));
        else if (!last)
            note_off(0);
        if (last && s == 0)
            note_on(0, 33);                            /* tiefes A zum Schluss                    */
        if (with_lead) {
            int n = lead[c][s];
            if (n > 0)
                note_on(4, n);
            else if (n < 0)
                note_off(4);
        }
        if (s == 0 || s == 8 || (s == 6 && !last))
            kick();
        if (last) {
            if (s == 0)
                noise_hit(0x10, 6, 0);                 /* Becken zum Schluss                      */
        } else if (s == 4 || s == 12) {
            noise_hit(0x16, 15, 0);                    /* Snare                                   */
        } else if ((s % 2) == 0) {
            noise_hit(0x1F, 24, 8);                    /* Hi-Hat                                  */
        }
        if (s == 15) {
            int v;
            for (v = 0; v < 3; v++)
                note_off((unsigned)(1 + v));
        }
        play_ms(STEP_MS);
    }
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Teil 2: Effekte
//────────────────────────────────────────────────────────────────────────────────────────────────
static void sweep(unsigned ch, int from64, int to64, unsigned ms)
{
    unsigned i;
    for (i = 0; i <= ms; i++) {
        set_pitch64(ch, from64 + (to64 - from64) * (int)i / (int)ms);
        play_ms(1);
    }
}

static void effects(void)
{
    int i;

    printf("  Laser\n");
    set_patch(4, &p_laser);
    for (i = 0; i < 3; i++) {
        note_on(4, 100);
        sweep(4, 100 * 64, 64 * 64, 180);
        note_off(4);
        play_ms(120);
    }
    play_ms(300);

    printf("  Sprung\n");
    set_patch(4, &p_lead);
    note_on(4, 60);
    sweep(4, 60 * 64, 84 * 64, 160);
    note_off(4);
    play_ms(500);

    printf("  Muenze\n");
    set_patch(4, &p_bell);
    note_on(4, 83);
    play_ms(80);
    note_on(4, 88);
    play_ms(600);
    note_off(4);
    play_ms(300);

    printf("  Power-up\n");
    for (i = 0; i < 3; i++) {
        static const int arp[4] = { 72, 76, 79, 84 };
        int k;
        for (k = 0; k < 4; k++) {
            note_on(4, arp[k] + i * 5);
            play_ms(45);
        }
    }
    note_off(4);
    play_ms(500);

    printf("  Explosion\n");
    w(0x60 + 24 + 7, 0);
    w(0xA0 + 24 + 7, 4);                               /* langsam abklingen                       */
    w(0xC0 + 24 + 7, 4);
    w(0xE0 + 24 + 7, 0x26);
    w(0x0F, 0x80 | 0x1C);
    w(0x08, 7);
    w(0x08, 0x40 | 7);
    set_patch(5, &p_rumble);                           /* das Rauschen ist auf dem Chip leise:    */
    note_on(5, 40);                                    /* tiefes Grollen dazu                     */
    for (i = 0x1C; i >= 0; i--) {                      /* Rauschen wird immer dunkler             */
        w(0x0F, (uint8_t)(0x80 | i));
        set_pitch64(5, 40 * 64 - (0x1C - i) * 28);
        play_ms(45);
    }
    w(0x08, 7);
    note_off(5);
    play_ms(800);
}

static void wav_header(uint32_t frames)
{
    uint8_t  h[44];
    uint32_t data = frames * 4u;
    uint32_t v[11];
    int      i;
    /* RIFF-Kopf, Zahlen little-endian */
    v[0] = 0x46464952u; v[1] = 36u + data; v[2] = 0x45564157u; v[3] = 0x20746D66u; v[4] = 16u;
    v[5] = 1u | (2u << 16); v[6] = Q9_AUDIOOUT_RATE; v[7] = Q9_AUDIOOUT_RATE * 4u;
    v[8] = 4u | (16u << 16); v[9] = 0x61746164u; v[10] = data;
    for (i = 0; i < 44; i++)
        h[i] = (uint8_t)(v[i / 4] >> (8 * (i % 4)));
    fseek(wav, 0, SEEK_SET);
    fwrite(h, sizeof(h), 1, wav);
}

int main(int argc, char **argv)
{
    int pass;
    int bar;

    if (argc == 3 && argv[1][0] == '-' && argv[1][1] == '-' && argv[1][2] == 'w') {
        wav = fopen(argv[2], "wb");
        if (!wav) {
            printf("FAIL: %s nicht anlegbar\n", argv[2]);
            return 1;
        }
        wav_header(0);
    } else if (argc == 3 && argv[1][0] == '-' && argv[1][1] == '-' && argv[1][2] == 'v') {
        static const uint8_t zero[0x40];
        vgm = fopen(argv[2], "wb");
        if (!vgm) {
            printf("FAIL: %s nicht anlegbar\n", argv[2]);
            return 1;
        }
        fwrite(zero, sizeof(zero), 1, vgm);            /* Kopf am Ende                            */
    } else if (q9_audioout_open(&ao, Q9_AUDIOOUT_RATE) != 0) {
        printf("FAIL: keine Tonausgabe auf diesem Wirtssystem\n");
        return 1;
    }
    ym2151_init(&opm, 0);
    set_patch(0, &p_bass);
    set_patch(1, &p_organ);
    set_patch(2, &p_organ);
    set_patch(3, &p_organ);
    set_patch(4, &p_lead);
    set_patch(6, &p_kick);
    set_patch(7, &p_noise);
    w(0x18, 0xCC);                                     /* LFO etwa 6 Hz                           */
    w(0x19, 0x80 | 24);                                /* PMD 24                                  */
    w(0x1B, 0x02);                                     /* Dreieck                                 */

    printf("YM2151-Demo, Teil 1: Musik\n");
    for (pass = 0; pass < 2; pass++)
        for (bar = 0; bar < 4; bar++)
            play_bar(bar, pass == 1, 0);
    play_bar(0, 1, 1);
    play_ms(1500);

    printf("Teil 2: Effekte\n");
    effects();

    if (vgm) {
        vgm_flush_wait();
        fputc(0x66, vgm);
        vgm_header();
        fclose(vgm);
        printf("Ende: %u Samples (%.1f s) in VGM\n", (unsigned)vgm_samples, vgm_samples / 44100.0);
        return 0;
    }
    if (wav) {
        wav_header(wav_frames);
        fclose(wav);
        printf("Ende: %u Frames in WAV\n", (unsigned)wav_frames);
        return 0;
    }
    while (q9_audioout_queued(&ao) > 0)
        sleep_ms(10);
    sleep_ms(50);
    q9_audioout_close(&ao);
    printf("Ende (%u Frames Stille durch Verzug)\n", (unsigned)ao.silence_frames);
    return 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF 18_demo_ym2151.c                                                                   Ver. 0.20
//────────────────────────────────────────────────────────────────────────────────────────────────
