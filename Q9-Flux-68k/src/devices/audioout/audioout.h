//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   audioout.h                                                                     Ver. 0.10
// Owner:  AF
// Desc.:  Host-Tonausgabe: gibt 16-Bit-Stereo-PCM ueber den Lautsprecher des Wirtsrechners aus.
//         Erste Stufe der Sound-Emulation (YM2151, s. Q9-Flux-Devices/ym2151): Klanggeraete
//         erzeugen ihre Tonwerte im Emulator-Thread und legen sie hier ab, das Wirtssystem holt
//         sie in seinem eigenen Audio-Thread ab.
//
//         **Ringpuffer mit genau einem Schreiber und einem Leser:** Schreiber ist der
//         Emulator-Thread (q9_audioout_write), Leser der Audio-Thread des Wirtssystems. Beide
//         Seiten fassen nur ihren eigenen Zaehler an (wr bzw. rd), deshalb kommt der Puffer ohne
//         Sperre aus; die Zaehler laufen frei und werden erst beim Zugriff maskiert.
//
//         **Leerlauf:** Fehlen Tonwerte, wenn das Wirtssystem welche braucht (Emulator zu
//         langsam, Debugger-Halt), fuellt der Audio-Thread mit Stille auf und zaehlt die Frames
//         in silence_frames -- kein Knacken durch alte Pufferreste, kein Blockieren.
//
//         **Backends:** macOS ueber AudioToolbox (AudioQueue, Q9_HAVE_COREAUDIO). Auf anderen
//         Wirtssystemen meldet q9_audioout_open() -1, der Emulator laeuft dann ohne Ton weiter.
//
// Call:   #include "../devices/audioout/audioout.h"
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version: Ringpuffer + macOS-AudioQueue-Backend                │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#ifndef Q9_AUDIOOUT_H
#define Q9_AUDIOOUT_H

#include <stdint.h>

#define Q9_AUDIOOUT_RATE        48000u                 /* Standard-Abtastrate (Hz)                */
#define Q9_AUDIOOUT_RING_FRAMES 8192u                  /* Zweierpotenz, ca. 170 ms bei 48 kHz     */
#define Q9_AUDIOOUT_BUF_FRAMES  480u                   /* je Wirtspuffer: 10 ms bei 48 kHz        */
#define Q9_AUDIOOUT_NUM_BUFS    3                      /* Wirtspuffer im Umlauf                   */

typedef struct q9_audioout {
    int16_t           ring[Q9_AUDIOOUT_RING_FRAMES * 2u]; /* L/R abwechselnd                      */
    volatile uint32_t wr;                              /* geschriebene Frames (Emulator-Thread)   */
    volatile uint32_t rd;                              /* abgeholte Frames (Audio-Thread)         */
    volatile uint32_t silence_frames;                  /* mit Stille aufgefuellte Frames          */
    volatile int      running;                         /* 1 = Puffer werden neu eingereiht        */
    unsigned          rate;                            /* Abtastrate in Hz                        */
    int               open;                            /* 1 = Backend laeuft                      */
    void             *queue;                           /* Backend-Handle (AudioQueueRef)          */
    void             *bufs[Q9_AUDIOOUT_NUM_BUFS];      /* Backend-Puffer (AudioQueueBufferRef)    */
} q9_audioout_t;

//════════════════════════════════════════════════════════════════════════════════════════════════
// Function: q9_audioout_open
// Desc.:    Startet die Tonausgabe mit 'rate' Hz, 16 Bit, Stereo. Bis Daten kommen, laeuft Stille.
// Call:     if (q9_audioout_open(&ao, Q9_AUDIOOUT_RATE) != 0) ... kein Ton ...
// Return:   0 = ok, -1 = kein Backend auf diesem Wirtssystem oder Fehler beim Oeffnen
//════════════════════════════════════════════════════════════════════════════════════════════════
int q9_audioout_open(q9_audioout_t *ao, unsigned rate);

//════════════════════════════════════════════════════════════════════════════════════════════════
// Function: q9_audioout_close
// Desc.:    Haelt die Ausgabe sofort an und gibt das Backend frei (noch gepufferte Werte
//           verfallen). Mehrfacher Aufruf und Aufruf ohne erfolgreiches open sind erlaubt.
// Call:     q9_audioout_close(&ao)
//════════════════════════════════════════════════════════════════════════════════════════════════
void q9_audioout_close(q9_audioout_t *ao);

//════════════════════════════════════════════════════════════════════════════════════════════════
// Function: q9_audioout_space / q9_audioout_queued
// Desc.:    Freie bzw. noch nicht abgeholte Frames im Ringpuffer (Momentaufnahme; der
//           Audio-Thread kann waehrenddessen weitere abholen, nie weniger Platz schaffen).
// Call:     n = q9_audioout_space(&ao);   q = q9_audioout_queued(&ao);
//════════════════════════════════════════════════════════════════════════════════════════════════
uint32_t q9_audioout_space(const q9_audioout_t *ao);
uint32_t q9_audioout_queued(const q9_audioout_t *ao);

//════════════════════════════════════════════════════════════════════════════════════════════════
// Function: q9_audioout_write
// Desc.:    Legt bis zu 'frames' Stereo-Frames (L/R abwechselnd) in den Ringpuffer; blockiert nie.
// Call:     n = q9_audioout_write(&ao, lr, frames)
// Return:   tatsaechlich uebernommene Frames (kleiner als 'frames', wenn der Puffer voll ist)
//════════════════════════════════════════════════════════════════════════════════════════════════
uint32_t q9_audioout_write(q9_audioout_t *ao, const int16_t *lr, uint32_t frames);

#endif /* Q9_AUDIOOUT_H */
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF audioout.h                                                                         Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
