//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   mixer.h                                                                        Ver. 0.10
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
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version (Zeitsteuerung aus q9_ym2151.c 0.10 herausgeloest)    │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#ifndef Q9_MIXER_H
#define Q9_MIXER_H

#include <stdint.h>
#include "audioout.h"

#define Q9_MIXER_MAX_SRC         4
#define Q9_MIXER_MAX_CATCHUP_MS  100u
#define Q9_MIXER_CUSHION_MS      40u     /* Vorlauf gegen Schwankungen des Wirts             */

/* Quelle: 'frames' Stereo-Frames bei 'rate' Hz nach lr erzeugen (und dabei weiterlaufen). */
typedef void (*q9_mix_render_fn)(void *state, int16_t *lr, uint32_t frames, uint32_t rate);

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
} q9_mixer_t;

void q9_mixer_init(q9_mixer_t *m, q9_audioout_t *out);
int  q9_mixer_add (q9_mixer_t *m, q9_mix_render_fn fn, void *state);  /* 0 = ok, -1 = voll  */
void q9_mixer_poll(q9_mixer_t *m, uint32_t now_ms);

#endif /* Q9_MIXER_H */
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF mixer.h                                                                            Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
