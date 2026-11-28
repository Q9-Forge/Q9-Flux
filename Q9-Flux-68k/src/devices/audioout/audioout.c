//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   audioout.c                                                                     Ver. 0.10
// Owner:  AF
// Desc.:  Host-Tonausgabe, s. audioout.h. Ringpuffer (plattformunabhaengig) plus Backend:
//         macOS = AudioToolbox/AudioQueue mit drei 10-ms-Puffern; die AudioQueue ruft
//         aq_callback() in ihrem eigenen Thread auf, sobald ein Puffer abgespielt ist.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┼──────
// 26-11-28│ 0.10 │ Initiale Version: Ringpuffer + macOS-AudioQueue-Backend                │ Ada
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include "audioout.h"
#include <string.h>

#ifdef Q9_HAVE_COREAUDIO
#include <AudioToolbox/AudioToolbox.h>
#endif

#define RING_MASK (Q9_AUDIOOUT_RING_FRAMES - 1u)

//────────────────────────────────────────────────────────────────────────────────────────────────
// Ringpuffer: wr gehoert dem Emulator-Thread, rd dem Audio-Thread. Jede Seite liest den Zaehler
// der anderen mit ACQUIRE und veroeffentlicht den eigenen mit RELEASE, damit die Tonwerte vor
// dem Zaehler sichtbar sind.
//────────────────────────────────────────────────────────────────────────────────────────────────
uint32_t q9_audioout_queued(const q9_audioout_t *ao)
{
    uint32_t wr = __atomic_load_n(&ao->wr, __ATOMIC_ACQUIRE);
    uint32_t rd = __atomic_load_n(&ao->rd, __ATOMIC_ACQUIRE);
    return wr - rd;
}

uint32_t q9_audioout_space(const q9_audioout_t *ao)
{
    return Q9_AUDIOOUT_RING_FRAMES - q9_audioout_queued(ao);
}

uint32_t q9_audioout_write(q9_audioout_t *ao, const int16_t *lr, uint32_t frames)
{
    uint32_t wr    = ao->wr;                           /* nur dieser Thread schreibt wr           */
    uint32_t space = q9_audioout_space(ao);
    uint32_t i;

    if (frames > space)
        frames = space;
    for (i = 0; i < frames; i++) {
        uint32_t idx = (wr + i) & RING_MASK;
        ao->ring[idx * 2u]      = lr[i * 2u];
        ao->ring[idx * 2u + 1u] = lr[i * 2u + 1u];
    }
    __atomic_store_n(&ao->wr, wr + frames, __ATOMIC_RELEASE);
    return frames;
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: take_frames
// Desc.:    Audio-Thread: holt bis zu 'want' Frames nach 'out' und fuellt den Rest mit Stille.
//────────────────────────────────────────────────────────────────────────────────────────────────
#ifdef Q9_HAVE_COREAUDIO
static void take_frames(q9_audioout_t *ao, int16_t *out, uint32_t want)
{
    uint32_t rd   = ao->rd;                            /* nur dieser Thread schreibt rd           */
    uint32_t wr   = __atomic_load_n(&ao->wr, __ATOMIC_ACQUIRE);
    uint32_t have = wr - rd;
    uint32_t n    = have < want ? have : want;
    uint32_t i;

    for (i = 0; i < n; i++) {
        uint32_t idx = (rd + i) & RING_MASK;
        out[i * 2u]      = ao->ring[idx * 2u];
        out[i * 2u + 1u] = ao->ring[idx * 2u + 1u];
    }
    if (n < want) {
        memset(out + n * 2u, 0, (size_t)(want - n) * 4u);
        ao->silence_frames += want - n;
    }
    __atomic_store_n(&ao->rd, rd + n, __ATOMIC_RELEASE);
}

static void aq_callback(void *user, AudioQueueRef queue, AudioQueueBufferRef buf)
{
    q9_audioout_t *ao   = (q9_audioout_t *)user;
    uint32_t       want = buf->mAudioDataBytesCapacity / 4u;

    take_frames(ao, (int16_t *)buf->mAudioData, want);
    buf->mAudioDataByteSize = want * 4u;
    if (ao->running)
        AudioQueueEnqueueBuffer(queue, buf, 0, NULL);
}
#endif

int q9_audioout_open(q9_audioout_t *ao, unsigned rate)
{
    memset(ao, 0, sizeof(*ao));
    ao->rate = rate;
#ifdef Q9_HAVE_COREAUDIO
    {
        AudioStreamBasicDescription fmt;
        AudioQueueRef               queue = NULL;
        int                         i;

        memset(&fmt, 0, sizeof(fmt));
        fmt.mSampleRate       = (Float64)rate;
        fmt.mFormatID         = kAudioFormatLinearPCM;
        fmt.mFormatFlags      = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        fmt.mBytesPerPacket   = 4;
        fmt.mFramesPerPacket  = 1;
        fmt.mBytesPerFrame    = 4;
        fmt.mChannelsPerFrame = 2;
        fmt.mBitsPerChannel   = 16;

        /* Rueckruf-RunLoop NULL: die AudioQueue ruft aq_callback in ihrem eigenen Thread auf. */
        if (AudioQueueNewOutput(&fmt, aq_callback, ao, NULL, NULL, 0, &queue) != noErr)
            return -1;
        ao->queue   = queue;
        ao->running = 1;
        for (i = 0; i < Q9_AUDIOOUT_NUM_BUFS; i++) {
            AudioQueueBufferRef buf = NULL;
            if (AudioQueueAllocateBuffer(queue, Q9_AUDIOOUT_BUF_FRAMES * 4u, &buf) != noErr) {
                q9_audioout_close(ao);
                return -1;
            }
            ao->bufs[i] = buf;
            aq_callback(ao, queue, buf);               /* mit Stille vorfuellen und einreihen     */
        }
        if (AudioQueueStart(queue, NULL) != noErr) {
            q9_audioout_close(ao);
            return -1;
        }
        ao->open = 1;
        return 0;
    }
#else
    return -1;
#endif
}

void q9_audioout_close(q9_audioout_t *ao)
{
#ifdef Q9_HAVE_COREAUDIO
    if (ao->queue) {
        ao->running = 0;
        AudioQueueStop((AudioQueueRef)ao->queue, true);
        AudioQueueDispose((AudioQueueRef)ao->queue, true); /* gibt auch die Puffer frei          */
        ao->queue = NULL;
    }
#endif
    ao->open = 0;
}
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF audioout.c                                                                         Ver. 0.10
//────────────────────────────────────────────────────────────────────────────────────────────────
