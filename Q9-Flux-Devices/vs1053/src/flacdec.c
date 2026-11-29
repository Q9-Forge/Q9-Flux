//-------------------------------------------------------------------------------------------------
// File:        flacdec.c
//
// Description: FLAC frame decoder, see flacdec.h. A bounded bit reader over the caller's buffer
//              notes "read past the end" (-> FLACDEC_MORE) and "invalid data" (-> FLACDEC_BAD);
//              running out of data takes precedence, since bits read beyond the end are zeros.
// Owner:       afoe / ada
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-29| 0.10| Initial version                                                          | ada
//---------+-----+--------------------------------------------------------------------------+------

#include "flacdec.h"

typedef struct {
    const uint8_t *p;
    uint32_t       end;             /* buffer end, in bits                                      */
    uint32_t       pos;             /* read position, in bits                                   */
    int            over;            /* read past the end                                        */
    int            bad;             /* invalid data                                             */
} br_t;

#define BR_CHECK(b)                                                                           \
    do {                                                                                      \
        if ((b)->over)                                                                        \
            return FLACDEC_MORE;                                                              \
        if ((b)->bad)                                                                         \
            return FLACDEC_BAD;                                                               \
    } while (0)

/* n = 0..32 bits, MSB first */
static uint32_t br_bits(br_t *b, unsigned n)
{
    uint64_t acc = 0;
    uint32_t first;
    uint32_t last;
    uint32_t i;

    if (n == 0)
        return 0;
    if (n > b->end - b->pos) {
        b->over = 1;
        b->pos  = b->end;
        return 0;
    }
    first = b->pos >> 3;
    last  = (b->pos + n - 1u) >> 3;
    for (i = first; i <= last; i++)
        acc = (acc << 8) | b->p[i];
    acc >>= (last + 1u) * 8u - (b->pos + n);
    b->pos += n;
    return (uint32_t)(acc & ((UINT64_C(1) << n) - 1u));
}

/* n = 0..31 bits, two's complement */
static int32_t br_sbits(br_t *b, unsigned n)
{
    uint32_t u = br_bits(b, n);
    if (n == 0)
        return 0;
    if (u & (UINT32_C(1) << (n - 1u)))
        return (int32_t)((int64_t)u - ((int64_t)1 << n));
    return (int32_t)u;
}

/* Unary code: number of 0 bits before the next 1 bit. */
static uint32_t br_unary(br_t *b)
{
    uint32_t q = 0;
    while (b->pos < b->end) {
        unsigned off = b->pos & 7u;
        unsigned x   = (unsigned)(uint8_t)(b->p[b->pos >> 3] << off);
        if (x == 0) {
            q += 8u - off;
            b->pos += 8u - off;
            continue;
        }
        while (!(x & 0x80u)) {
            x <<= 1;
            q++;
            b->pos++;
        }
        b->pos++;
        return q;
    }
    b->over = 1;
    return 0;
}

/* Arithmetic shift right, also for negative values (portable). */
static int64_t asr64(int64_t v, unsigned s)
{
    return v >= 0 ? v >> s : -((-v - 1) >> s) - 1;
}

static unsigned crc8(const uint8_t *p, uint32_t n)
{
    unsigned c = 0;
    while (n--) {
        unsigned k;
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c & 0x80u) ? ((c << 1) ^ 0x07u) & 0xFFu : (c << 1) & 0xFFu;
    }
    return c;
}

static unsigned crc16(const uint8_t *p, uint32_t n)
{
    unsigned c = 0;
    while (n--) {
        unsigned k;
        c ^= (unsigned)*p++ << 8;
        for (k = 0; k < 8; k++)
            c = (c & 0x8000u) ? ((c << 1) ^ 0x8005u) & 0xFFFFu : (c << 1) & 0xFFFFu;
    }
    return c;
}

//-------------------------------------------------------------------------------------------------
// STREAMINFO
//-------------------------------------------------------------------------------------------------
int flacdec_streaminfo(flacdec_info_t *in, const uint8_t *p, uint32_t len)
{
    if (len < FLACDEC_SI_SIZE)
        return FLACDEC_MORE;
    in->min_block = ((uint32_t)p[0] << 8) | p[1];
    in->max_block = ((uint32_t)p[2] << 8) | p[3];
    in->min_frame = ((uint32_t)p[4] << 16) | ((uint32_t)p[5] << 8) | p[6];
    in->max_frame = ((uint32_t)p[7] << 16) | ((uint32_t)p[8] << 8) | p[9];
    in->rate      = ((uint32_t)p[10] << 12) | ((uint32_t)p[11] << 4) | ((uint32_t)p[12] >> 4);
    in->channels  = ((p[12] >> 1) & 7u) + 1u;
    in->bps       = ((((unsigned)p[12] & 1u) << 4) | ((unsigned)p[13] >> 4)) + 1u;
    in->total     = ((uint64_t)(p[13] & 0x0Fu) << 32) | ((uint32_t)p[14] << 24) |
                    ((uint32_t)p[15] << 16) | ((uint32_t)p[16] << 8) | p[17];
    if (in->rate == 0 || in->bps < 4u || in->max_block < 16u)
        return FLACDEC_BAD;
    return FLACDEC_OK;
}

//-------------------------------------------------------------------------------------------------
// Subframes
//-------------------------------------------------------------------------------------------------
/* Residual after 'order' warm-up samples, into s[order..block-1]. */
static int residual(br_t *b, int32_t *s, uint32_t block, unsigned order)
{
    unsigned method = br_bits(b, 2);
    unsigned porder = br_bits(b, 4);
    unsigned pbits  = method ? 5u : 4u;
    unsigned esc    = method ? 31u : 15u;
    uint32_t parts  = UINT32_C(1) << porder;
    uint32_t psize  = block >> porder;
    uint32_t i      = order;
    uint32_t p;

    BR_CHECK(b);
    if (method > 1u || (block & (parts - 1u)) != 0 || psize < order)
        return FLACDEC_BAD;
    for (p = 0; p < parts; p++) {
        unsigned k = br_bits(b, pbits);
        uint32_t n = p == 0 ? psize - order : psize;
        uint32_t j;
        if (k == esc) {                                /* unencoded, k bits each            */
            unsigned rb = br_bits(b, 5);
            for (j = 0; j < n; j++)
                s[i++] = br_sbits(b, rb);
        } else {
            for (j = 0; j < n; j++) {
                uint32_t q = br_unary(b);
                uint32_t u;
                if (b->over)
                    return FLACDEC_MORE;
                if (k && q > (UINT32_C(0xFFFFFFFF) >> k))
                    return FLACDEC_BAD;
                u      = (q << k) | br_bits(b, k);
                s[i++] = (int32_t)((u >> 1) ^ (0u - (u & 1u)));
            }
        }
        BR_CHECK(b);
    }
    return FLACDEC_OK;
}

static void fixed_predict(int32_t *s, uint32_t n, unsigned order)
{
    uint32_t i;
    switch (order) {
    case 1:
        for (i = 1; i < n; i++)
            s[i] = (int32_t)((int64_t)s[i] + s[i - 1]);
        break;
    case 2:
        for (i = 2; i < n; i++)
            s[i] = (int32_t)((int64_t)s[i] + 2 * (int64_t)s[i - 1] - s[i - 2]);
        break;
    case 3:
        for (i = 3; i < n; i++)
            s[i] = (int32_t)((int64_t)s[i] + 3 * ((int64_t)s[i - 1] - s[i - 2]) + s[i - 3]);
        break;
    case 4:
        for (i = 4; i < n; i++)
            s[i] = (int32_t)((int64_t)s[i] + 4 * ((int64_t)s[i - 1] + s[i - 3]) -
                             6 * (int64_t)s[i - 2] - s[i - 4]);
        break;
    default:                                           /* order 0: residual = signal         */
        break;
    }
}

static void lpc_predict(int32_t *s, uint32_t n, unsigned order, const int32_t *coef, unsigned shift)
{
    uint32_t i;
    for (i = order; i < n; i++) {
        int64_t  sum = 0;
        unsigned j;
        for (j = 0; j < order; j++)
            sum += (int64_t)coef[j] * s[i - 1u - j];
        s[i] = (int32_t)((int64_t)s[i] + asr64(sum, shift));
    }
}

static int subframe(br_t *b, int32_t *s, uint32_t block, unsigned sbps)
{
    unsigned type;
    unsigned wasted = 0;
    uint32_t i;
    int      r;

    if (br_bits(b, 1) != 0)                            /* zero padding bit                   */
        b->bad = 1;
    type = br_bits(b, 6);
    if (br_bits(b, 1)) {                               /* wasted bits per sample             */
        wasted = br_unary(b) + 1u;
        if (wasted >= sbps)
            b->bad = 1;
        else
            sbps -= wasted;
    }
    BR_CHECK(b);

    if (type == 0) {                                   /* CONSTANT                           */
        int32_t v = br_sbits(b, sbps);
        BR_CHECK(b);
        for (i = 0; i < block; i++)
            s[i] = v;
    } else if (type == 1) {                            /* VERBATIM                           */
        for (i = 0; i < block && !b->over; i++)
            s[i] = br_sbits(b, sbps);
        BR_CHECK(b);
    } else if (type >= 8u && type <= 12u) {            /* FIXED, order 0..4                  */
        unsigned order = type - 8u;
        if (order > block)
            return FLACDEC_BAD;
        for (i = 0; i < order; i++)
            s[i] = br_sbits(b, sbps);
        r = residual(b, s, block, order);
        if (r != FLACDEC_OK)
            return r;
        fixed_predict(s, block, order);
    } else if (type >= 32u) {                          /* LPC, order 1..32                   */
        unsigned order = type - 31u;
        unsigned prec;
        int32_t  shift;
        int32_t  coef[32];
        if (order > block)
            return FLACDEC_BAD;
        for (i = 0; i < order; i++)
            s[i] = br_sbits(b, sbps);
        prec  = br_bits(b, 4) + 1u;
        shift = br_sbits(b, 5);
        if (prec == 16u || shift < 0)
            b->bad = 1;
        for (i = 0; i < order; i++)
            coef[i] = br_sbits(b, prec);
        BR_CHECK(b);
        r = residual(b, s, block, order);
        if (r != FLACDEC_OK)
            return r;
        lpc_predict(s, block, order, coef, (unsigned)shift);
    } else {
        return FLACDEC_BAD;                            /* reserved subframe type             */
    }
    if (wasted)
        for (i = 0; i < block; i++)
            s[i] = (int32_t)((uint32_t)s[i] << wasted);
    return FLACDEC_OK;
}

//-------------------------------------------------------------------------------------------------
// Frames
//-------------------------------------------------------------------------------------------------
static const uint32_t rate_tab[12] = {
    0, 88200, 176400, 192000, 8000, 16000, 22050, 24000, 32000, 44100, 48000, 96000
};
static const unsigned bps_tab[8] = { 0, 8, 12, 0, 16, 20, 24, 32 };

int flacdec_frame(flacdec_frame_t *f, const flacdec_info_t *info, const uint8_t *p, uint32_t len,
                  uint32_t *used)
{
    unsigned bs_code, sr_code, ca, ss_code, nch, c, b0, extra, bps;
    uint32_t block, rate, hdr, i, n;
    br_t     b;

    *used = 0;
    if (len < 2)
        return FLACDEC_MORE;
    if (p[0] != 0xFFu || (p[1] & 0xFEu) != 0xF8u)
        return FLACDEC_BAD;
    if (len < 6)
        return FLACDEC_MORE;
    bs_code = p[2] >> 4;
    sr_code = p[2] & 15u;
    ca      = p[3] >> 4;
    ss_code = (p[3] >> 1) & 7u;
    if (bs_code == 0 || sr_code == 15u || ca > 10u || ss_code == 3u || (p[3] & 1u))
        return FLACDEC_BAD;

    /* frame or sample number, coded like UTF-8 (1..7 bytes) */
    hdr = 4;
    b0  = p[hdr];
    if (b0 < 0x80u)
        extra = 0;
    else if ((b0 & 0xE0u) == 0xC0u)
        extra = 1;
    else if ((b0 & 0xF0u) == 0xE0u)
        extra = 2;
    else if ((b0 & 0xF8u) == 0xF0u)
        extra = 3;
    else if ((b0 & 0xFCu) == 0xF8u)
        extra = 4;
    else if ((b0 & 0xFEu) == 0xFCu)
        extra = 5;
    else if (b0 == 0xFEu)
        extra = 6;
    else
        return FLACDEC_BAD;
    if (len < hdr + 1u + extra + 5u)                   /* + block size, rate, CRC-8          */
        return FLACDEC_MORE;
    for (i = 1; i <= extra; i++)
        if ((p[hdr + i] & 0xC0u) != 0x80u)
            return FLACDEC_BAD;
    hdr += 1u + extra;

    if (bs_code == 1u) {
        block = 192;
    } else if (bs_code <= 5u) {
        block = UINT32_C(576) << (bs_code - 2u);
    } else if (bs_code == 6u) {
        block = p[hdr] + 1u;
        hdr += 1;
    } else if (bs_code == 7u) {
        block = (((uint32_t)p[hdr] << 8) | p[hdr + 1]) + 1u;
        hdr += 2;
    } else {
        block = UINT32_C(256) << (bs_code - 8u);
    }
    if (sr_code == 0) {
        rate = info ? info->rate : 0;
    } else if (sr_code < 12u) {
        rate = rate_tab[sr_code];
    } else if (sr_code == 12u) {
        rate = p[hdr] * 1000u;
        hdr += 1;
    } else if (sr_code == 13u) {
        rate = ((uint32_t)p[hdr] << 8) | p[hdr + 1];
        hdr += 2;
    } else {
        rate = (((uint32_t)p[hdr] << 8) | p[hdr + 1]) * 10u;
        hdr += 2;
    }
    if (crc8(p, hdr) != p[hdr])
        return FLACDEC_BAD;
    hdr += 1;
    bps = ss_code ? bps_tab[ss_code] : (info ? info->bps : 0u);
    if (bps < 4u || bps > FLACDEC_MAX_BPS || block > FLACDEC_MAX_BLOCK || rate == 0)
        return FLACDEC_BAD;

    /* subframes; the side channel has one bit more */
    nch    = ca < 8u ? ca + 1u : 2u;
    b.p    = p;
    b.end  = len * 8u;
    b.pos  = hdr * 8u;
    b.over = 0;
    b.bad  = 0;
    for (c = 0; c < nch; c++) {
        unsigned side = (ca == 8u && c == 1u) || (ca == 9u && c == 0u) || (ca == 10u && c == 1u);
        int      r    = subframe(&b, f->ch[c < 2u ? c : 2u], block, bps + side);
        if (r != FLACDEC_OK)
            return r;
    }

    /* zero padding to a byte, CRC-16 over the whole frame */
    b.pos = (b.pos + 7u) & ~7u;
    if (b.pos + 16u > b.end)
        return FLACDEC_MORE;
    n = b.pos >> 3;
    if (crc16(p, n) != (((unsigned)p[n] << 8) | p[n + 1]))
        return FLACDEC_BAD;
    *used = n + 2u;

    /* stereo decorrelation */
    if (ca == 8u) {                                    /* left/side                          */
        for (i = 0; i < block; i++)
            f->ch[1][i] = (int32_t)((int64_t)f->ch[0][i] - f->ch[1][i]);
    } else if (ca == 9u) {                             /* side/right                         */
        for (i = 0; i < block; i++)
            f->ch[0][i] = (int32_t)((int64_t)f->ch[0][i] + f->ch[1][i]);
    } else if (ca == 10u) {                            /* mid/side                           */
        for (i = 0; i < block; i++) {
            int64_t side = f->ch[1][i];
            int64_t mid  = (int64_t)f->ch[0][i] * 2 + (side & 1);
            f->ch[0][i]  = (int32_t)((mid + side) / 2);
            f->ch[1][i]  = (int32_t)((mid - side) / 2);
        }
    }
    f->block    = block;
    f->rate     = rate;
    f->channels = nch;
    f->bps      = bps;
    return FLACDEC_OK;
}

uint32_t flacdec_sync(const uint8_t *p, uint32_t len)
{
    uint32_t i;
    if (len < 2)
        return 0;
    for (i = 1; i + 1u < len; i++)
        if (p[i] == 0xFFu && (p[i + 1] & 0xFEu) == 0xF8u)
            return i;
    return len - 1u;
}
