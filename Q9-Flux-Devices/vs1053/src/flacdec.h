//-------------------------------------------------------------------------------------------------
// File:        flacdec.h
//
// Description: Small FLAC decoder (RFC 9639) for the VS1053b emulation. Parses STREAMINFO and
//              decodes audio frames with all subframe types (CONSTANT, VERBATIM, FIXED, LPC),
//              partitioned Rice residuals with escape codes, wasted bits and the three stereo
//              decorrelation modes; frame header CRC-8 and frame CRC-16 are checked.
//
//              Restartable: flacdec_frame() decodes one frame from a byte buffer in one go. If the
//              buffer ends inside the frame it returns FLACDEC_MORE and the caller tries again
//              from the same start with more data; FLAC frames are independent of each other, so
//              no state is kept between calls.
//
//              Limits: 4..24 bits per sample, up to 16384 samples per block; up to 8 channels,
//              channels 3..8 are decoded (to stay in the bit stream) and dropped. No host malloc.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-29| 0.10| Initial version: STREAMINFO, frames, all subframe types, CRC checks      | ada
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_FLACDEC_H
#define Q9_FLACDEC_H

#include <stdint.h>

#define FLACDEC_MAX_BLOCK 16384u    /* samples per channel and frame                           */
#define FLACDEC_MAX_BPS   24u       /* bits per sample                                         */
#define FLACDEC_SI_SIZE   34u       /* bytes in a STREAMINFO block                             */

enum { FLACDEC_OK = 0, FLACDEC_MORE, FLACDEC_BAD };

typedef struct {
    uint32_t min_block;             /* samples per channel                                      */
    uint32_t max_block;
    uint32_t min_frame;             /* bytes, 0 = unknown                                       */
    uint32_t max_frame;
    uint32_t rate;                  /* Hz                                                       */
    unsigned channels;              /* 1..8                                                     */
    unsigned bps;                   /* bits per sample, 4..32                                   */
    uint64_t total;                 /* samples per channel in the stream, 0 = unknown           */
} flacdec_info_t;

typedef struct {
    int32_t  ch[3][FLACDEC_MAX_BLOCK];  /* channels 0 and 1; [2] takes channels 3..8          */
    uint32_t block;                 /* samples per channel in this frame                        */
    uint32_t rate;                  /* Hz                                                       */
    unsigned channels;              /* channels in the frame (1..8)                             */
    unsigned bps;                   /* bits per sample of the decoded samples                   */
} flacdec_frame_t;

/* Parse the 34-byte STREAMINFO block body. FLACDEC_OK, or FLACDEC_BAD for impossible values. */
int      flacdec_streaminfo(flacdec_info_t *info, const uint8_t *p, uint32_t len);

/* Decode the frame that starts at p[0] (len bytes available). FLACDEC_OK with *used = frame
   length in bytes, FLACDEC_MORE if the frame is not complete in p[], FLACDEC_BAD if p[] does not
   start a valid frame (or one beyond the limits). 'info' supplies rate/bps when the frame header
   refers to STREAMINFO. */
int      flacdec_frame(flacdec_frame_t *f, const flacdec_info_t *info, const uint8_t *p, uint32_t len,
                       uint32_t *used);

/* Offset of the next possible frame start (0xFF, 0xF8/0xF9) at p[1] or later; len - 1 if there is
   none (the last byte may begin a sync code), 0 for len < 2. */
uint32_t flacdec_sync(const uint8_t *p, uint32_t len);

#endif /* Q9_FLACDEC_H */
