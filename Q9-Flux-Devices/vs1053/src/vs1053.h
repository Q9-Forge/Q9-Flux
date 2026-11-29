//-------------------------------------------------------------------------------------------------
// File:        vs1053.h
//
// Description: Target-agnostic emulation of the VLSI Solution VS1053b audio decoder chip, as far
//              as a host program sees it: the 16 SCI control registers, the SDI data input with
//              its 2048-byte buffer and the DREQ line ("at least 32 bytes free"), MP3 decoding
//              (MPEG 1/2/2.5 layer III through minimp3), RIFF WAV playback (PCM 8/16 bit,
//              mono/stereo) and FLAC (flacdec.c, as with VLSI's FLAC patch loaded; here it is
//              always there), volume per channel, decode time, sample rate and header registers.
//              No host malloc is used.
//
//              FLAC: STREAMINFO gives rate and channels; streams above 48 kHz are decimated by 2
//              (88.2/96 kHz) or 4 (176.4/192 kHz) with a pair average, and AUDATA reports the
//              decimated rate (the chip's DAC runs at 48 kHz at most). 4..24 bits are cut to 16,
//              of more than two channels the first two are played. A FLAC frame is decoded when it
//              is complete, so behind the 2048-byte SDI buffer sits an internal stage of about two
//              frames (STREAMINFO max. frame size); HDAT1 = "fL", HDAT0 = 0.
//
//              Playback is clocked by rendering: vs1053_render() takes decoded samples as fast as
//              the output needs them and decodes further frames from the SDI buffer on demand;
//              the buffer drains in real time and DREQ rises again, as on the chip.
//
//              End of a file as on the chip: send 2052 fill bytes (0) so that the last frames
//              get through, then set SM_CANCEL. SM_RESET/SM_CANCEL take effect at once here.
//
//              Not emulated: AAC/Ogg/WMA/MIDI, the DSP RAM (SCI_WRAM/WRAMADDR accept writes and
//              ignore them, so plugin loading is harmless), bass/treble (SCI_BASS is stored only),
//              recording, the SPI timing.
// Owner:       afoe / ada
// Version:     0.20
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version: SCI, SDI buffer + DREQ, MP3 (minimp3), WAV, volume      | ada
// 26-11-29| 0.20| FLAC (flacdec.c) with decimation above 48 kHz; ID3v2 also before WAV/FLAC| ada
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_VS1053_H
#define Q9_VS1053_H

#include <stdint.h>
#include "../third_party/minimp3/minimp3.h"
#include "flacdec.h"

#define VS1053_SDI_SIZE   2048u     /* SDI input buffer, as on the chip                         */
#define VS1053_DREQ_ROOM  32u       /* DREQ high: at least this many bytes free                 */
#define VS1053_FILL_BYTES 2052u     /* fill bytes after a file (endFillByte = 0 here)           */
#define VS1053_PCM_FRAMES FLACDEC_MAX_BLOCK  /* decoded frames held at once (MP3: 1152)          */
#define VS1053_FLAC_STAGE 131072u   /* FLAC: complete frames are collected here                 */

/* SCI registers */
enum {
    VS1053_SCI_MODE = 0, VS1053_SCI_STATUS, VS1053_SCI_BASS, VS1053_SCI_CLOCKF,
    VS1053_SCI_DECODE_TIME, VS1053_SCI_AUDATA, VS1053_SCI_WRAM, VS1053_SCI_WRAMADDR,
    VS1053_SCI_HDAT0, VS1053_SCI_HDAT1, VS1053_SCI_AIADDR, VS1053_SCI_VOL,
    VS1053_SCI_AICTRL0, VS1053_SCI_AICTRL1, VS1053_SCI_AICTRL2, VS1053_SCI_AICTRL3
};

/* SCI_MODE bits used here */
#define VS1053_SM_RESET   0x0004u
#define VS1053_SM_CANCEL  0x0008u
#define VS1053_SM_SDINEW  0x0800u

enum { VS1053_FMT_NONE = 0, VS1053_FMT_MP3, VS1053_FMT_WAV, VS1053_FMT_FLAC };

typedef struct vs1053 {
    uint16_t sci[16];

    uint8_t  sdi[VS1053_SDI_SIZE + VS1053_DREQ_ROOM]; /* undecoded input, linear             */
    uint32_t sdi_len;

    int      format;                /* VS1053_FMT_*                                             */
    mp3dec_t mp3;
    int16_t  pcm[2u * VS1053_PCM_FRAMES];           /* current decoded frame, interleaved     */
    uint32_t pcm_frames;            /* frames in pcm[]                                          */
    uint32_t pcm_pos;               /* next frame to take                                       */
    uint32_t rate;                  /* sample rate of the stream                                */
    int      channels;              /* 1 or 2                                                   */
    int      wav_bits;              /* WAV: 8 or 16                                             */
    uint32_t wav_left;              /* WAV: bytes left in the data chunk                        */
    uint32_t wav_skip;              /* bytes still to discard (RIFF chunk, ID3v2 tag, FLAC meta)*/

    flacdec_info_t  flac_info;      /* FLAC: STREAMINFO                                         */
    flacdec_frame_t flac;           /* FLAC: last decoded frame, per channel                    */
    uint8_t  fstage[VS1053_FLAC_STAGE]; /* FLAC: input behind the SDI buffer, frame aligned     */
    uint32_t fstage_len;
    uint32_t flac_target;           /* FLAC: keep the stage filled up to this many bytes        */
    uint32_t flac_retry;            /* FLAC: frame incomplete, try again at this stage length   */
    unsigned flac_dec;              /* FLAC: decimation factor 1, 2 or 4                        */
    int      flac_last;             /* FLAC: the last metadata block has begun                  */

    uint64_t decoded;               /* frames decoded since the last reset/cancel (DECODE_TIME) */
    uint32_t underruns;             /* output frames that had no data while a stream was open  */

    /* linear resampler stream rate -> output rate */
    uint32_t rs_pos;                /* 16.16 between rs_prev and rs_cur                          */
    int16_t  rs_prev[2];
    int16_t  rs_cur[2];
} vs1053_t;

void     vs1053_init(vs1053_t *v);                                  /* power-on state           */
void     vs1053_reset(vs1053_t *v);                                 /* XRESET / SM_RESET        */
void     vs1053_sci_write(vs1053_t *v, unsigned reg, uint16_t val);
uint16_t vs1053_sci_read(const vs1053_t *v, unsigned reg);
uint32_t vs1053_sdi_write(vs1053_t *v, const uint8_t *data, uint32_t len); /* bytes accepted */
int      vs1053_dreq(const vs1053_t *v);                            /* 1 = 32 bytes or more free */

/* Render 'frames' stereo frames at 'out_rate' Hz (decodes on demand, silence without data). */
void     vs1053_render(vs1053_t *v, int16_t *lr, uint32_t frames, uint32_t out_rate);

#endif /* Q9_VS1053_H */
