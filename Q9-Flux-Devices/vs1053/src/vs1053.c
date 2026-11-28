//-------------------------------------------------------------------------------------------------
// File:        vs1053.c
//
// Description: VLSI Solution VS1053b core, see vs1053.h. Data path: SDI bytes -> linear input
//              buffer -> format detection (RIFF/WAVE, otherwise MP3; an ID3v2 tag is skipped)
//              -> one decoded frame in pcm[] -> linear resampler to the output rate -> volume.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: SCI, SDI buffer + DREQ, MP3 (minimp3), WAV, volume      | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "vs1053.h"
#include <string.h>

#define STATUS_VER   0x0040u    /* SS_VER = 4: VS1053                                         */
#define DECODE_MIN   1600u      /* MP3: decode only with this much input (one frame + header) */
#define FMT_WAVHDR   3          /* internal: inside the RIFF header, before the data chunk    */

/* 0.5 dB steps: 32768 * 10^(-r * 0.5 / 20), r = 0..11; every 12 steps (6 dB) halve. */
static const uint16_t vol_frac[12] = {
    32768, 30935, 29205, 27571, 26029, 24573, 23198, 21900, 20675, 19519, 18427, 17396
};

static uint32_t gain_q15(unsigned att)
{
    if (att >= 0xFEu)
        return 0;
    return (uint32_t)vol_frac[att % 12u] >> (att / 12u);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void consume(vs1053_t *v, uint32_t n)
{
    if (n >= v->sdi_len) {
        v->sdi_len = 0;
        return;
    }
    memmove(v->sdi, v->sdi + n, v->sdi_len - n);
    v->sdi_len -= n;
}

/* End of the current stream: forget input and decoder state (SM_CANCEL, end of a WAV file). */
static void stream_end(vs1053_t *v)
{
    v->format     = VS1053_FMT_NONE;
    v->pcm_frames = 0;
    v->pcm_pos    = 0;
    v->wav_left   = 0;
    mp3dec_init(&v->mp3);
}

//-------------------------------------------------------------------------------------------------
// API: reset, SCI, SDI, DREQ
//-------------------------------------------------------------------------------------------------
void vs1053_init(vs1053_t *v)
{
    vs1053_reset(v);
}

void vs1053_reset(vs1053_t *v)
{
    memset(v, 0, sizeof(*v));
    v->sci[VS1053_SCI_MODE]   = VS1053_SM_SDINEW;
    v->sci[VS1053_SCI_STATUS] = STATUS_VER;
    mp3dec_init(&v->mp3);
}

void vs1053_sci_write(vs1053_t *v, unsigned reg, uint16_t val)
{
    reg &= 15u;
    switch (reg) {
    case VS1053_SCI_MODE:
        if (val & VS1053_SM_RESET) {               /* software reset: like XRESET           */
            vs1053_reset(v);
            return;
        }
        v->sci[reg] = val;
        if (val & VS1053_SM_CANCEL) {              /* cancel: drop input, end the stream    */
            v->sdi_len = 0;
            stream_end(v);
            v->sci[reg] &= (uint16_t)~VS1053_SM_CANCEL;
        }
        return;
    case VS1053_SCI_STATUS:
        v->sci[reg] = (uint16_t)((val & ~0x00F0u) | STATUS_VER);   /* version is read-only   */
        return;
    case VS1053_SCI_DECODE_TIME:                   /* seconds; "write 0 twice" resets        */
        v->sci[reg] = val;
        v->decoded  = 0;
        return;
    case VS1053_SCI_HDAT0:
    case VS1053_SCI_HDAT1:
        return;                                    /* read-only                              */
    default:                                       /* BASS, CLOCKF, AUDATA, WRAM, VOL, ...   */
        v->sci[reg] = val;
        return;
    }
}

uint16_t vs1053_sci_read(const vs1053_t *v, unsigned reg)
{
    reg &= 15u;
    if (reg == VS1053_SCI_DECODE_TIME) {
        uint64_t t = v->sci[reg] + (v->rate ? v->decoded / v->rate : 0u);
        return (uint16_t)(t > 0xFFFFu ? 0xFFFFu : t);
    }
    return v->sci[reg];
}

uint32_t vs1053_sdi_write(vs1053_t *v, const uint8_t *data, uint32_t len)
{
    uint32_t room = VS1053_SDI_SIZE - (v->sdi_len < VS1053_SDI_SIZE ? v->sdi_len : VS1053_SDI_SIZE);
    if (len > room)
        len = room;
    memcpy(v->sdi + v->sdi_len, data, len);
    v->sdi_len += len;
    return len;
}

int vs1053_dreq(const vs1053_t *v)
{
    return v->sdi_len + VS1053_DREQ_ROOM <= VS1053_SDI_SIZE;
}

//-------------------------------------------------------------------------------------------------
// Format detection and RIFF header
//-------------------------------------------------------------------------------------------------
static void set_audata(vs1053_t *v)
{
    v->sci[VS1053_SCI_AUDATA] = (uint16_t)((v->rate & 0xFFFEu) | (v->channels == 2 ? 1u : 0u));
}

/* Decide the format from the first bytes of a stream (needs 12 bytes). */
static void detect(vs1053_t *v)
{
    if (v->sdi_len < 12)
        return;
    if (memcmp(v->sdi, "RIFF", 4) == 0 && memcmp(v->sdi + 8, "WAVE", 4) == 0) {
        consume(v, 12);
        v->format   = FMT_WAVHDR;
        v->wav_skip = 0;
        return;
    }
    if (memcmp(v->sdi, "ID3", 3) == 0 && v->sdi_len >= 10) {
        /* ID3v2: size as four 7-bit bytes, plus 10 header bytes (+10 footer) */
        uint32_t size = ((uint32_t)(v->sdi[6] & 0x7F) << 21) | ((uint32_t)(v->sdi[7] & 0x7F) << 14) |
                        ((uint32_t)(v->sdi[8] & 0x7F) << 7) | (v->sdi[9] & 0x7Fu);
        v->wav_skip = size + 10u + ((v->sdi[5] & 0x10u) ? 10u : 0u);
    }
    v->format = VS1053_FMT_MP3;
}

static void wav_header(vs1053_t *v)
{
    while (v->format == FMT_WAVHDR) {
        uint32_t size;
        if (v->wav_skip) {                         /* rest of a chunk we do not need        */
            uint32_t n = v->wav_skip < v->sdi_len ? v->wav_skip : v->sdi_len;
            consume(v, n);
            v->wav_skip -= n;
            if (v->wav_skip)
                return;
        }
        if (v->sdi_len < 8)
            return;
        size = rd_le32(v->sdi + 4);
        if (memcmp(v->sdi, "fmt ", 4) == 0) {
            if (v->sdi_len < 8u + 16u)
                return;
            v->channels = rd_le16(v->sdi + 10) == 2 ? 2 : 1;
            v->rate     = rd_le32(v->sdi + 12);
            v->wav_bits = rd_le16(v->sdi + 22) == 8 ? 8 : 16;
            v->sci[VS1053_SCI_HDAT1] = 0x7665;     /* "ve": WAV                              */
            v->sci[VS1053_SCI_HDAT0] = (uint16_t)(rd_le32(v->sdi + 16) / 8u > 0xFFFFu
                                                  ? 0xFFFFu : rd_le32(v->sdi + 16) / 8u);
            set_audata(v);
            consume(v, 8);
            v->wav_skip = size + (size & 1u);
        } else if (memcmp(v->sdi, "data", 4) == 0) {
            consume(v, 8);
            v->wav_left = (size == 0 || size == 0xFFFFFFFFu) ? 0xFFFFFFFFu : size;
            v->format   = VS1053_FMT_WAV;
        } else {
            consume(v, 8);
            v->wav_skip = size + (size & 1u);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Decode the next frame into pcm[] (interleaved stereo). Returns 1 if there are frames.
//-------------------------------------------------------------------------------------------------
static int decode_mp3(vs1053_t *v)
{
    int tries;
    for (tries = 0; tries < 8; tries++) {
        mp3dec_frame_info_t info;
        int                 n;

        if (v->wav_skip) {                         /* ID3v2 tag                              */
            uint32_t k = v->wav_skip < v->sdi_len ? v->wav_skip : v->sdi_len;
            consume(v, k);
            v->wav_skip -= k;
            if (v->wav_skip)
                return 0;
        }
        if (v->sdi_len >= 12 && memcmp(v->sdi, "RIFF", 4) == 0) {   /* next file is a WAV   */
            stream_end(v);
            return 0;
        }
        if (v->sdi_len < DECODE_MIN)
            return 0;
        memset(&info, 0, sizeof(info));
        n = mp3dec_decode_frame(&v->mp3, v->sdi, (int)v->sdi_len, v->pcm, &info);
        if (n > 0 && info.frame_offset >= 0 && (uint32_t)info.frame_offset + 4u <= v->sdi_len) {
            const uint8_t *h = v->sdi + info.frame_offset;
            v->sci[VS1053_SCI_HDAT1] = (uint16_t)((h[0] << 8) | h[1]);
            v->sci[VS1053_SCI_HDAT0] = (uint16_t)((h[2] << 8) | h[3]);
        }
        if (info.frame_bytes > 0)
            consume(v, (uint32_t)info.frame_bytes);
        if (n > 0) {
            int i;
            v->channels = info.channels == 2 ? 2 : 1;
            v->rate     = (uint32_t)info.hz;
            set_audata(v);
            if (v->channels == 1)                  /* widen mono to stereo, from the end    */
                for (i = n - 1; i >= 0; i--) {
                    v->pcm[i * 2 + 1] = v->pcm[i];
                    v->pcm[i * 2]     = v->pcm[i];
                }
            v->pcm_frames = (uint32_t)n;
            v->pcm_pos    = 0;
            return 1;
        }
        if (info.frame_bytes == 0)
            return 0;                              /* needs more input                      */
    }
    return 0;
}

static int decode_wav(vs1053_t *v)
{
    uint32_t bpf   = (uint32_t)v->channels * (uint32_t)(v->wav_bits / 8);
    uint32_t avail = v->sdi_len < v->wav_left ? v->sdi_len : v->wav_left;
    uint32_t n     = avail / bpf;
    uint32_t i;
    const uint8_t *p = v->sdi;

    if (n > MINIMP3_MAX_SAMPLES_PER_FRAME / 2)
        n = MINIMP3_MAX_SAMPLES_PER_FRAME / 2;
    if (n == 0) {
        if (v->wav_left < bpf)                     /* data chunk done: end of the file      */
            stream_end(v);
        return 0;
    }
    for (i = 0; i < n; i++) {
        int16_t l, r;
        if (v->wav_bits == 8) {
            l = (int16_t)(((int)p[0] - 128) << 8);
            r = v->channels == 2 ? (int16_t)(((int)p[1] - 128) << 8) : l;
        } else {
            l = (int16_t)rd_le16(p);
            r = v->channels == 2 ? (int16_t)rd_le16(p + 2) : l;
        }
        v->pcm[i * 2]     = l;
        v->pcm[i * 2 + 1] = r;
        p += bpf;
    }
    consume(v, n * bpf);
    if (v->wav_left != 0xFFFFFFFFu)
        v->wav_left -= n * bpf;
    v->pcm_frames = n;
    v->pcm_pos    = 0;
    return 1;
}

static int decode_more(vs1053_t *v)
{
    if (v->format == VS1053_FMT_NONE)
        detect(v);
    if (v->format == FMT_WAVHDR)
        wav_header(v);
    if (v->format == VS1053_FMT_MP3)
        return decode_mp3(v);
    if (v->format == VS1053_FMT_WAV)
        return decode_wav(v);
    return 0;
}

/* Next input frame of the stream into out[2]; silence if there is none. */
static void next_input(vs1053_t *v, int16_t *out)
{
    if (v->pcm_pos >= v->pcm_frames && !decode_more(v)) {
        out[0] = 0;
        out[1] = 0;
        if (v->format != VS1053_FMT_NONE)
            v->underruns++;
        return;
    }
    out[0] = v->pcm[v->pcm_pos * 2];
    out[1] = v->pcm[v->pcm_pos * 2 + 1];
    v->pcm_pos++;
    v->decoded++;
}

void vs1053_render(vs1053_t *v, int16_t *lr, uint32_t frames, uint32_t out_rate)
{
    uint32_t gl = gain_q15(v->sci[VS1053_SCI_VOL] >> 8);
    uint32_t gr = gain_q15(v->sci[VS1053_SCI_VOL] & 0xFFu);
    uint32_t step;
    uint32_t i;

    if (v->pcm_pos >= v->pcm_frames && v->rate == 0)
        (void)decode_more(v);                      /* learn the rate of a new stream        */
    if (v->rate == 0 || out_rate == 0) {
        memset(lr, 0, (size_t)frames * 4u);
        return;
    }
    step = (uint32_t)(((uint64_t)v->rate << 16) / out_rate);
    for (i = 0; i < frames; i++) {
        int32_t f;
        int32_t a;
        int32_t b;
        v->rs_pos += step;
        while (v->rs_pos >= 0x10000u) {
            v->rs_pos -= 0x10000u;
            v->rs_prev[0] = v->rs_cur[0];
            v->rs_prev[1] = v->rs_cur[1];
            next_input(v, v->rs_cur);
        }
        f = (int32_t)v->rs_pos;
        a = v->rs_prev[0] + (int32_t)(((int64_t)(v->rs_cur[0] - v->rs_prev[0]) * f) / 65536);
        b = v->rs_prev[1] + (int32_t)(((int64_t)(v->rs_cur[1] - v->rs_prev[1]) * f) / 65536);
        lr[i * 2]     = (int16_t)((a * (int32_t)gl) / 32768);
        lr[i * 2 + 1] = (int16_t)((b * (int32_t)gr) / 32768);
    }
}
