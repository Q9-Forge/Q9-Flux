//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   mixer.h                                                                        Ver. 0.30
// Owner:  AF
// Desc.:  Host-Mischer: mehrere Klangquellen (YM2151, VS1053b, ...) teilen sich die eine
//         Host-Tonausgabe (audioout.h). Die Hauptschleife ruft q9_mixer_poll() einmal je Runde;
//         der Mischer rechnet die seit der letzten Runde vergangene Wanduhrzeit in Frames um,
//         laesst jede Quelle so viele Frames erzeugen (dabei laufen auch deren Timer/Decoder
//         weiter), summiert sie und legt das Ergebnis in den Ringpuffer der Ausgabe.
//
//         Ohne Ausgabe (out == NULL oder nicht geoeffnet) wird trotzdem gerechnet und verworfen,
//         damit Timer-Interrupts und Wiedergabetempo stimmen. Nach einem langen Halt (Debugger)
//         werden hoechstens Q9_MIXER_MAX_CATCHUP_MS nachgeholt.
//
//         Quellenwahl und Klang (0.20): src_mask waehlt, welche Quellen in die Summe gehen (Bit i
//         = i-te angemeldete Quelle; abgewaehlte Quellen laufen trotzdem weiter, damit Timer und
//         Decoder die Zeit halten). Ein optionaler Nachbearbeiter (Klangregler LMC1992) bekommt
//         die Summe vor der Ausgabe.
//
//         Mitschnitt (0.30): q9_mixer_record() schreibt die Summe zusaetzlich als WAV (48 kHz,
//         16 Bit, Stereo; Wirt little-endian), auch ohne Tonausgabe. Der Dateikopf wird nach jedem
//         Block nachgezogen, die Datei ist also jederzeit lesbar.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version (Zeitsteuerung aus q9_ym2151.c 0.10 herausgeloest)    │ Ada
// 26-11-28│ 0.20 │ Quellenwahl (src_mask) und Nachbearbeiter fuer den Klangregler          │ Ada
// 26-11-28│ 0.30 │ WAV-Mitschnitt der Summe (q9_mixer_record)                              │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#ifndef Q9_MIXER_H
#define Q9_MIXER_H

#include <stdint.h>
#include <stdio.h>
#include "audioout.h"

#define Q9_MIXER_MAX_SRC         4
#define Q9_MIXER_MAX_CATCHUP_MS  100u
#define Q9_MIXER_CUSHION_MS      40u     /* Vorlauf gegen Schwankungen des Wirts             */

/* Quelle: 'frames' Stereo-Frames bei 'rate' Hz nach lr erzeugen (und dabei weiterlaufen). */
typedef void (*q9_mix_render_fn)(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

/* Nachbearbeiter: Summe 'frames' Stereo-Frames bei 'rate' Hz an Ort und Stelle veraendern. */
typedef void (*q9_mix_post_fn)(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

typedef struct {
    q9_mix_render_fn fn;
    void            *state;
} q9_mix_src_t;

typedef struct {
    q9_audioout_t *out;                  /* NULL oder nicht offen: rechnen und verwerfen     */
    q9_mix_src_t   src[Q9_MIXER_MAX_SRC];
    int            n;
    uint32_t       last_ms;
    uint32_t       frac;                 /* Rest von elapsed_ms * rate / 1000                */
    int            started;
    uint8_t        src_mask;             /* Bit i: Quelle i geht in die Summe (Reset: alle)   */
    q9_mix_post_fn post;                 /* NULL: keine Nachbearbeitung                      */
    void          *post_state;
    FILE          *wav;                  /* Mitschnitt, NULL = aus                           */
    uint32_t       wav_frames;
} q9_mixer_t;

void q9_mixer_init(q9_mixer_t *m, q9_audioout_t *out);
int  q9_mixer_add (q9_mixer_t *m, q9_mix_render_fn fn, void *state);  /* 0 = ok, -1 = voll  */
void q9_mixer_poll(q9_mixer_t *m, uint32_t now_ms);
void q9_mixer_set_mask(q9_mixer_t *m, uint8_t mask);
void q9_mixer_set_post(q9_mixer_t *m, q9_mix_post_fn fn, void *state);
int  q9_mixer_record(q9_mixer_t *m, const char *path);                /* 0 = ok, -1 = Fehler */

#endif /* Q9_MIXER_H */
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF mixer.h                                                                            Ver. 0.30
//────────────────────────────────────────────────────────────────────────────────────────────────
