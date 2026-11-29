//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   mixer.c                                                                        Ver. 0.30
// Owner:  AF
// Desc.:  Host-Mischer, s. mixer.h.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version (Zeitsteuerung aus q9_ym2151.c 0.10 herausgeloest)    │ Ada
// 26-11-28│ 0.20 │ Quellenwahl (src_mask) und Nachbearbeiter fuer den Klangregler          │ Ada
// 26-11-28│ 0.30 │ WAV-Mitschnitt der Summe (q9_mixer_record)                              │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include "mixer.h"
#include <string.h>

#define CHUNK_FRAMES 256u

void q9_mixer_init(q9_mixer_t *m, q9_audioout_t *out)
{
    memset(m, 0, sizeof(*m));
    m->out      = out;
    m->src_mask = 0xFFu;
}

void q9_mixer_set_mask(q9_mixer_t *m, uint8_t mask)
{
    m->src_mask = mask;
}

void q9_mixer_set_post(q9_mixer_t *m, q9_mix_post_fn fn, void *state)
{
    m->post       = fn;
    m->post_state = state;
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// WAV-Mitschnitt: Kopf mit der aktuellen Laenge (RIFF, little-endian wie der Wirt).
//────────────────────────────────────────────────────────────────────────────────────────────────
static void wav_header(q9_mixer_t *m)
{
    uint8_t  h[44];
    uint32_t data = m->wav_frames * 4u;
    uint32_t v[11];
    int      i;
    v[0] = 0x46464952u; v[1] = 36u + data; v[2] = 0x45564157u; v[3] = 0x20746D66u; v[4] = 16u;
    v[5] = 1u | (2u << 16); v[6] = Q9_AUDIOOUT_RATE; v[7] = Q9_AUDIOOUT_RATE * 4u;
    v[8] = 4u | (16u << 16); v[9] = 0x61746164u; v[10] = data;
    for (i = 0; i < 44; i++)
        h[i] = (uint8_t)(v[i / 4] >> (8 * (i % 4)));
    fseek(m->wav, 0, SEEK_SET);
    fwrite(h, sizeof(h), 1, m->wav);
    fseek(m->wav, 0, SEEK_END);
}

int q9_mixer_record(q9_mixer_t *m, const char *path)
{
    m->wav = fopen(path, "wb");
    if (!m->wav)
        return -1;
    m->wav_frames = 0;
    wav_header(m);
    return 0;
}

int q9_mixer_add(q9_mixer_t *m, q9_mix_render_fn fn, void *state)
{
    if (m->n >= Q9_MIXER_MAX_SRC || !fn)
        return -1;
    m->src[m->n].fn    = fn;
    m->src[m->n].state = state;
    m->n++;
    return 0;
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Stille vor dem Ton, damit der Wirt etwas mehr abholen kann, als je Runde kommt (am Anfang und
// nach einem Leerlaufen erneut).
//────────────────────────────────────────────────────────────────────────────────────────────────
static void keep_cushion(q9_audioout_t *out)
{
    static const int16_t zero[CHUNK_FRAMES * 2u];
    uint32_t want = Q9_AUDIOOUT_RATE / 1000u * Q9_MIXER_CUSHION_MS;

    if (q9_audioout_queued(out) >= Q9_AUDIOOUT_RATE / 1000u * 5u)
        return;
    while (want > 0) {
        uint32_t n = want < CHUNK_FRAMES ? want : CHUNK_FRAMES;
        if (q9_audioout_write(out, zero, n) == 0)
            break;
        want -= n;
    }
}

void q9_mixer_poll(q9_mixer_t *m, uint32_t now_ms)
{
    int16_t  sum[CHUNK_FRAMES * 2u];
    int16_t  part[CHUNK_FRAMES * 2u];
    uint32_t elapsed;
    uint32_t frames;
    int      audible;

    if (!m->started) {
        m->started = 1;
        m->last_ms = now_ms;
        return;
    }
    elapsed = now_ms - m->last_ms;
    if (elapsed == 0)
        return;
    m->last_ms = now_ms;
    if (elapsed > Q9_MIXER_MAX_CATCHUP_MS)
        elapsed = Q9_MIXER_MAX_CATCHUP_MS;

    frames  = (elapsed * Q9_AUDIOOUT_RATE + m->frac) / 1000u;
    m->frac = (elapsed * Q9_AUDIOOUT_RATE + m->frac) % 1000u;
    audible = m->out && m->out->open;
    if (audible)
        keep_cushion(m->out);
    while (frames > 0) {
        uint32_t n = frames < CHUNK_FRAMES ? frames : CHUNK_FRAMES;
        uint32_t i;
        int      s;
        memset(sum, 0, (size_t)n * 4u);
        for (s = 0; s < m->n; s++) {
            m->src[s].fn(m->src[s].state, part, n, Q9_AUDIOOUT_RATE);   /* laeuft immer */
            if (!((m->src_mask >> s) & 1u))
                continue;
            for (i = 0; i < n * 2u; i++) {
                int32_t v = (int32_t)sum[i] + part[i];
                sum[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
            }
        }
        if (m->post)
            m->post(m->post_state, sum, n, Q9_AUDIOOUT_RATE);
        if (audible)
            (void)q9_audioout_write(m->out, sum, n);   /* voll: verwerfen, Wirtsuhr driftet */
        if (m->wav) {
            fwrite(sum, (size_t)n * 4u, 1, m->wav);
            m->wav_frames += n;
            wav_header(m);
        }
        frames -= n;
    }
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF mixer.c                                                                            Ver. 0.30
//────────────────────────────────────────────────────────────────────────────────────────────────
