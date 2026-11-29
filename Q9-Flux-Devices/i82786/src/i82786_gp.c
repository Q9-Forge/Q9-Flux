//-------------------------------------------------------------------------------------------------
// File:        i82786_gp.c
//
// Description: Graphics Processor (GP) command queue and drawing engine for the Intel A82786.
//              Implements GCIP instruction fetch, GSTAT/GPOLL/GPOEM/GIMR exception handling,
//              LINK/CALL/RETURN/HALT/INTR_GEN/LOAD_REG/DUMP_REG, context commands, and core
//              drawing and blit operations (POINT, LINE, LINE_OE, RECT, BIT_BLT, BIT_BLT_M,
//              D-Step EBITBLT, SCAN_LINES, INCR_POINT).
// Owner:       afoe / ida
// Version:     0.30
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.30| Initial Version: GP command queue and core drawing/blit operations       | ida
// 26-11-27| 0.40| Stage 4: add CIRCLE, ARC_IN/EX, POLYGON, POLYLINE, INCR_POINT, CHAR      | ida
//---------+-----+--------------------------------------------------------------------------+------

#include "i82786.h"
#include <stdlib.h>

#define GP_MAX_SAFE_CMDS 65536u

/* GP Control Register IDs for LOAD_REG / DUMP_REG (Intel Manual Table 2-4) */
#define GP_REGID_GPOEM   0x0003u
#define GP_REGID_GIMR    0x0004u
#define GP_REGID_GSP     0x010Cu
#define GP_REGID_GCNT    0x0015u

//-------------------------------------------------------------------------------------------------
// Function:    gp_vram_read16
// Description: Read a 16-bit word from graphics VRAM at an even 22-bit byte address.
// Parameter:   const i82786_t *dev                     device state
//              uint32_t addr                           22-bit VRAM byte address
// Return:      uint16_t                                16-bit word value (0 if out of range)
//-------------------------------------------------------------------------------------------------
static uint16_t gp_vram_read16(const i82786_t *dev, uint32_t addr)
{
    addr &= 0x3FFFFEu;
    if (addr + 1u >= dev->vram_size)
        return 0;
    return (uint16_t)(((uint16_t)dev->vram[addr] << 8) | dev->vram[addr + 1u]);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_vram_write16
// Description: Write a 16-bit word to graphics VRAM at an even 22-bit byte address.
// Parameter:   i82786_t *dev                           device state
//              uint32_t addr                           22-bit VRAM byte address
//              uint16_t val                            16-bit word value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_vram_write16(i82786_t *dev, uint32_t addr, uint16_t val)
{
    addr &= 0x3FFFFEu;
    if (addr + 1u >= dev->vram_size)
        return;
    dev->vram[addr]      = (uint8_t)(val >> 8);
    dev->vram[addr + 1u] = (uint8_t)(val & 0xFFu);
    dev->display_dirty   = 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_fetch16
// Description: Fetch the next 16-bit word from the GP command queue and advance GCIP by 2.
// Parameter:   i82786_t *dev                           device state
// Return:      uint16_t                                fetched 16-bit instruction/parameter word
//-------------------------------------------------------------------------------------------------
static uint16_t gp_fetch16(i82786_t *dev)
{
    uint16_t w = gp_vram_read16(dev, dev->gp_ip);
    dev->gp_ip = (dev->gp_ip + 2u) & 0x3FFFFEu;
    return w;
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_enter_poll
// Description: Transition GP into Poll State (GPOLL = 1) and latch a GP interrupt if GPOLL
//              (bit 7) is unmasked in GIMR.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_enter_poll(i82786_t *dev)
{
    int was_poll = (dev->gp_status & I82786_GSTAT_GPOLL) ? 1 : 0;
    dev->gp_status |= I82786_GSTAT_GPOLL;
    if (!was_poll && !(dev->gp_imr & I82786_GSTAT_GPOLL))
        dev->gp_irq_latched = 1;
    i82786_update_irq_bits(dev);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_set_exception
// Description: Set a status flag in GSTAT, enter Poll State if unmasked in GPOEM, and update IRQ.
// Parameter:   i82786_t *dev                           device state
//              uint16_t bit                            GSTAT bitmask to set
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_set_exception(i82786_t *dev, uint16_t bit)
{
    uint16_t m = bit & 0x007Fu;
    dev->gp_status |= m;
    if (m & ~dev->gp_imr)
        dev->gp_irq_latched = 1;
    if (((bit & 0x003Fu) && !(dev->gp_poem & (bit & 0x003Fu))) || (bit & I82786_GSTAT_GRCD))
        gp_enter_poll(dev);
    else
        i82786_update_irq_bits(dev);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_apply_rop
// Description: Apply one of the 16 Intel 82786 logical operations (Table 2-8) with color mask.
// Parameter:   uint8_t src                             source pixel value
//              uint8_t dst                             destination pixel value
//              uint8_t fcode                           logical operation code (0..15)
//              uint8_t mask                            color bit mask
// Return:      uint8_t                                 resulting pixel value
//-------------------------------------------------------------------------------------------------
static uint8_t gp_apply_rop(uint8_t src, uint8_t dst, uint8_t fcode, uint8_t mask)
{
    uint8_t res;
    switch (fcode & 0x0Fu) {
    case 0x0u: res = 0x00u;                    break;
    case 0x1u: res = (uint8_t)(src & dst);     break;
    case 0x2u: res = (uint8_t)(~src & dst);    break;
    case 0x3u: res = dst;                      break;
    case 0x4u: res = (uint8_t)(src & ~dst);    break;
    case 0x5u: res = src;                      break;
    case 0x6u: res = (uint8_t)(src ^ dst);     break;
    case 0x7u: res = (uint8_t)(src | dst);     break;
    case 0x8u: res = (uint8_t)(~src & ~dst);   break;
    case 0x9u: res = (uint8_t)(~src ^ dst);    break;
    case 0xAu: res = (uint8_t)(~src);          break;
    case 0xBu: res = (uint8_t)(~src | dst);    break;
    case 0xCu: res = (uint8_t)(~dst);          break;
    case 0xDu: res = (uint8_t)(src | ~dst);    break;
    case 0xEu: res = (uint8_t)(~src | ~dst);   break;
    default:   res = 0xFFu;                    break;
    }
    return (uint8_t)((dst & ~mask) | (res & mask));
}

//-------------------------------------------------------------------------------------------------
// Function:    bm_stride_bytes
// Description: Compute the even-byte row stride for a bitmap given xmax and bpp.
// Parameter:   uint16_t xmax                           bitmap width minus 1
//              uint8_t bpp                             bits per pixel (1, 2, 4, or 8)
// Return:      uint32_t                                row stride in bytes (even)
//-------------------------------------------------------------------------------------------------
static uint32_t bm_stride_bytes(uint16_t xmax, uint8_t bpp)
{
    uint32_t bits  = (uint32_t)xmax * (uint32_t)bpp;
    uint32_t words = (bits + 15u) / 16u;
    if (words == 0u)
        words = 1u;
    return words * 2u;
}

//-------------------------------------------------------------------------------------------------
// Function:    bm_read_pixel
// Description: Read a single pixel from any bitmap in VRAM (MSB-left 82786 word order).
// Parameter:   const i82786_t *dev                     device state
//              uint32_t base                           bitmap origin address in VRAM
//              uint32_t stride                         bitmap row stride in bytes
//              uint8_t bpp                             bits per pixel (1, 2, 4, or 8)
//              int32_t x                               pixel X coordinate
//              int32_t y                               pixel Y coordinate
// Return:      uint8_t                                 pixel value right-justified
//-------------------------------------------------------------------------------------------------
static uint8_t bm_read_pixel(const i82786_t *dev, uint32_t base, uint32_t stride,
                             uint8_t bpp, int32_t x, int32_t y)
{
    uint32_t bit_off  = (uint32_t)x * (uint32_t)bpp;
    uint32_t word_off = (bit_off >> 4) * 2u;
    int      shift    = 16 - (int)(bit_off & 15u) - (int)bpp;
    uint16_t w        = gp_vram_read16(dev, base + (uint32_t)y * stride + word_off);
    uint8_t  pmask    = (uint8_t)((1u << bpp) - 1u);
    return (uint8_t)((w >> shift) & pmask);
}

//-------------------------------------------------------------------------------------------------
// Function:    bm_write_pixel
// Description: Write a single pixel into the active bitmap with clipping, PICK mode, and ROP.
// Parameter:   i82786_t *dev                           device state
//              int32_t x                               pixel X coordinate
//              int32_t y                               pixel Y coordinate
//              uint8_t src_col                         source color value
//              int is_blit                             1 for BitBlt/CharBlt (GBCOV), 0 for geom
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void bm_write_pixel(i82786_t *dev, int32_t x, int32_t y, uint8_t src_col, int is_blit)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    if (c->bm_bpp == 0u)
        return;

    if (x < c->clip_xmin || x > c->clip_xmax || y < c->clip_ymin || y > c->clip_ymax ||
        x < 0 || y < 0 || x > (int32_t)c->bm_xmax || y > (int32_t)c->bm_ymax) {
        gp_set_exception(dev, is_blit ? I82786_GSTAT_GBCOV : I82786_GSTAT_GBMOV);
        return;
    }

    if (c->pick_mode) {
        c->pick_mode = 0;
        gp_set_exception(dev, I82786_GSTAT_GPSC);
        return;
    }

    uint8_t  bpp      = c->bm_bpp;
    uint8_t  pmask    = (uint8_t)((1u << bpp) - 1u);
    uint32_t bit_off  = (uint32_t)x * (uint32_t)bpp;
    uint32_t addr     = c->bm_base + (uint32_t)y * c->bm_stride + (bit_off >> 4) * 2u;
    int      shift    = 16 - (int)(bit_off & 15u) - (int)bpp;
    uint16_t w        = gp_vram_read16(dev, addr);
    uint8_t  dst_col  = (uint8_t)((w >> shift) & pmask);
    uint8_t  cmask    = (uint8_t)(c->color_mask & pmask);
    uint8_t  new_col  = (uint8_t)(gp_apply_rop(src_col & pmask, dst_col, c->log_op, cmask) & pmask);
    uint16_t nw       = (uint16_t)((w & ~((uint16_t)pmask << shift)) | ((uint16_t)new_col << shift));

    if (nw != w)
        gp_vram_write16(dev, addr, nw);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_plot_textured
// Description: Plot a single geometric pixel using the current texture pattern and colors.
// Parameter:   i82786_t *dev                           device state
//              int32_t x                               pixel X coordinate
//              int32_t y                               pixel Y coordinate
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_plot_textured(i82786_t *dev, int32_t x, int32_t y)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    /* First pixel corresponds to MSB (bit 15) of texture pattern (Manual 2.10.23/28/29) */
    int bit = (c->texture & (uint16_t)(0x8000u >> (c->tex_bit & 15u))) ? 1 : 0;
    c->tex_bit = (uint8_t)((c->tex_bit + 1u) & 15u);

    if (bit)
        bm_write_pixel(dev, x, y, (uint8_t)(c->fg_color & 0xFFu), 0);
    else if (!c->tex_transp)
        bm_write_pixel(dev, x, y, (uint8_t)(c->bg_color & 0xFFu), 0);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_draw_line_seg
// Description: Draw a Bresenham line segment from (x0, y0) to (x1, y1) with optional endpoint.
// Parameter:   i82786_t *dev                           device state
//              int32_t x0                              start X
//              int32_t y0                              start Y
//              int32_t x1                              end X
//              int32_t y1                              end Y
//              int draw_end                            1 = draw endpoint, 0 = omit endpoint
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_draw_line_seg(i82786_t *dev, int32_t x0, int32_t y0,
                             int32_t x1, int32_t y1, int draw_end)
{
    int32_t dx  = abs((int)(x1 - x0));
    int32_t sx  = (x0 < x1) ? 1 : -1;
    int32_t dy  = -abs((int)(y1 - y0));
    int32_t sy  = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;

    for (;;) {
        if (x0 == x1 && y0 == y1) {
            if (draw_end)
                gp_plot_textured(dev, x0, y0);
            break;
        }
        gp_plot_textured(dev, x0, y0);
        int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_bitblt
// Description: Execute BIT_BLT (same bitmap) or BIT_BLT_M (cross-bitmap) with overlap handling.
// Parameter:   i82786_t *dev                           device state
//              uint32_t src_base                       source bitmap origin address
//              uint16_t src_xmax                       source bitmap xmax
//              int32_t sx                              source rectangle X
//              int32_t sy                              source rectangle Y
//              int16_t dx                              rectangle width displacement
//              int16_t dy                              rectangle height displacement
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_bitblt(i82786_t *dev, uint32_t src_base, uint16_t src_xmax,
                           int32_t sx, int32_t sy, int16_t dx, int16_t dy)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    int32_t w = (dx >= 0) ? (int32_t)dx + 1 : -(int32_t)dx + 1;
    int32_t h = (dy >= 0) ? (int32_t)dy + 1 : -(int32_t)dy + 1;
    int32_t x_step = (dx >= 0) ? 1 : -1;
    int32_t y_step = (dy >= 0) ? 1 : -1;
    int32_t dst_x0 = c->gcpp_x;
    int32_t dst_y0 = c->gcpp_y;
    uint32_t src_stride = bm_stride_bytes(src_xmax, c->bm_bpp);

    /* Reverse iteration order on overlapping same-bitmap copies */
    int rev_x = (src_base == c->bm_base && dst_x0 > sx && x_step > 0);
    int rev_y = (src_base == c->bm_base && dst_y0 > sy && y_step > 0);

    for (int32_t iy = 0; iy < h; iy++) {
        int32_t ry = rev_y ? (h - 1 - iy) : iy;
        int32_t cur_sy = sy + ry * y_step;
        int32_t cur_dy = dst_y0 + ry * y_step;
        for (int32_t ix = 0; ix < w; ix++) {
            int32_t rx = rev_x ? (w - 1 - ix) : ix;
            int32_t cur_sx = sx + rx * x_step;
            int32_t cur_dx = dst_x0 + rx * x_step;
            uint8_t pix = bm_read_pixel(dev, src_base, src_stride, c->bm_bpp, cur_sx, cur_sy);
            bm_write_pixel(dev, cur_dx, cur_dy, pix, 1);
        }
    }
    c->gcpp_x = dst_x0 + (int32_t)dx;
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_ebitblt
// Description: Execute D-Step EBITBLT (D4h..D7h): expand 1-bpp source rectangle to active bpp.
// Parameter:   i82786_t *dev                           device state
//              uint8_t op                              opcode (D4h=EO, D5h=ET, D6h=ERO, D7h=ERT)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_ebitblt(i82786_t *dev, uint8_t op)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    uint16_t src_lo   = gp_fetch16(dev);
    uint16_t src_hi   = gp_fetch16(dev);
    uint16_t src_xmax = gp_fetch16(dev);
    (void)gp_fetch16(dev); /* src_ymax */
    int16_t  sx       = (int16_t)gp_fetch16(dev);
    int16_t  sy       = (int16_t)gp_fetch16(dev);
    uint16_t dx       = gp_fetch16(dev);
    uint16_t dy       = gp_fetch16(dev);

    uint32_t src_base   = ((uint32_t)(src_hi & 0x003Fu) << 16) | (uint32_t)(src_lo & 0xFFFEu);
    uint32_t src_stride = bm_stride_bytes(src_xmax, 1u);
    int      transp     = (op & 0x01u) ? 1 : 0;
    int      reverse    = (op & 0x02u) ? 1 : 0;
    uint8_t  fg         = (uint8_t)(c->fg_color & 0xFFu);
    uint8_t  bg         = (uint8_t)(c->bg_color & 0xFFu);

    for (uint32_t iy = 0; iy <= (uint32_t)dy; iy++) {
        for (uint32_t ix = 0; ix <= (uint32_t)dx; ix++) {
            uint8_t bit = bm_read_pixel(dev, src_base, src_stride, 1u,
                                        (int32_t)sx + (int32_t)ix, (int32_t)sy + (int32_t)iy);
            int32_t px = c->gcpp_x + (int32_t)ix;
            int32_t py = c->gcpp_y + (int32_t)iy;
            if (!reverse) {
                if (bit)
                    bm_write_pixel(dev, px, py, fg, 1);
                else if (!transp)
                    bm_write_pixel(dev, px, py, bg, 1);
            } else {
                if (!bit)
                    bm_write_pixel(dev, px, py, fg, 1);
                else if (!transp)
                    bm_write_pixel(dev, px, py, bg, 1);
            }
        }
    }
    c->gcpp_x += (int32_t)dx + (int32_t)c->char_space;
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_plot_circle_pt
// Description: Plot one point of a circle or arc, optionally filtering against an inclusion or
//              exclusion rectangle relative to the center.
// Parameter:   i82786_t *dev                           device state
//              int32_t x                               pixel X coordinate
//              int32_t y                               pixel Y coordinate
//              int mode                                0=circle, 1=arc_in, 2=arc_ex
//              int32_t xmin                            filter rect min X
//              int32_t ymin                            filter rect min Y
//              int32_t xmax                            filter rect max X
//              int32_t ymax                            filter rect max Y
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_plot_circle_pt(i82786_t *dev, int32_t x, int32_t y, int mode,
                              int32_t xmin, int32_t ymin, int32_t xmax, int32_t ymax)
{
    if (mode != 0) {
        int inside = (x >= xmin && x <= xmax && y >= ymin && y <= ymax);
        if (mode == 1 && !inside)
            return;
        if (mode == 2 && inside)
            return;
    }
    gp_plot_textured(dev, x, y);
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_draw_circle_or_arc
// Description: Draw a midpoint circle or inclusion/exclusion arc centered at GCPP.
// Parameter:   i82786_t *dev                           device state
//              int16_t radius                          circle radius (< 0 draws nothing)
//              int mode                                0=circle, 1=arc_in, 2=arc_ex
//              int32_t xmin                            filter rect min X
//              int32_t ymin                            filter rect min Y
//              int32_t xmax                            filter rect max X
//              int32_t ymax                            filter rect max Y
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_draw_circle_or_arc(i82786_t *dev, int16_t radius, int mode,
                                  int32_t xmin, int32_t ymin, int32_t xmax, int32_t ymax)
{
    if (radius < 0)
        return;

    int32_t cx = dev->gp_ctx.gcpp_x;
    int32_t cy = dev->gp_ctx.gcpp_y;
    dev->gp_ctx.tex_bit = 0;

    if (radius == 0) {
        gp_plot_circle_pt(dev, cx, cy, mode, xmin, ymin, xmax, ymax);
        return;
    }

    int32_t x = (int32_t)radius;
    int32_t y = 0;
    int32_t err = 1 - x;

    /* 8-way symmetric midpoint circle algorithm */
    while (x >= y) {
        gp_plot_circle_pt(dev, cx + x, cy + y, mode, xmin, ymin, xmax, ymax);
        if (y != 0)
            gp_plot_circle_pt(dev, cx + x, cy - y, mode, xmin, ymin, xmax, ymax);
        if (x != 0) {
            gp_plot_circle_pt(dev, cx - x, cy + y, mode, xmin, ymin, xmax, ymax);
            if (y != 0)
                gp_plot_circle_pt(dev, cx - x, cy - y, mode, xmin, ymin, xmax, ymax);
        }
        if (x != y) {
            gp_plot_circle_pt(dev, cx + y, cy + x, mode, xmin, ymin, xmax, ymax);
            if (y != 0)
                gp_plot_circle_pt(dev, cx - y, cy + x, mode, xmin, ymin, xmax, ymax);
            gp_plot_circle_pt(dev, cx + y, cy - x, mode, xmin, ymin, xmax, ymax);
            if (y != 0)
                gp_plot_circle_pt(dev, cx - y, cy - x, mode, xmin, ymin, xmax, ymax);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_poly
// Description: Execute POLYGON (73h) or POLYLINE (74h) from a VRAM vertex displacement array.
// Parameter:   i82786_t *dev                           device state
//              int close_poly                          1 = POLYGON (auto-close), 0 = POLYLINE
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_poly(i82786_t *dev, int close_poly)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    uint16_t lo    = gp_fetch16(dev);
    uint16_t hi    = gp_fetch16(dev);
    uint16_t count = gp_fetch16(dev);
    uint32_t addr  = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);

    int32_t start_x = c->gcpp_x;
    int32_t start_y = c->gcpp_y;
    int32_t cur_x   = start_x;
    int32_t cur_y   = start_y;
    c->tex_bit      = 0;

    for (uint16_t i = 0; i < count; i++) {
        int16_t dx = (int16_t)gp_vram_read16(dev, addr + (uint32_t)i * 4u);
        int16_t dy = (int16_t)gp_vram_read16(dev, addr + (uint32_t)i * 4u + 2u);
        int32_t nx = cur_x + dx;
        int32_t ny = cur_y + dy;
        int draw_end = (!close_poly && (i + 1u == count)) ? 1 : 0;
        gp_draw_line_seg(dev, cur_x, cur_y, nx, ny, draw_end);
        cur_x = nx;
        cur_y = ny;
    }

    if (close_poly && count > 0u) {
        gp_draw_line_seg(dev, cur_x, cur_y, start_x, start_y, 0);
        c->gcpp_x = start_x;
        c->gcpp_y = start_y;
    } else {
        c->gcpp_x = cur_x;
        c->gcpp_y = cur_y;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_incr_point
// Description: Execute INCR_POINT (B4h): draw a series of adjacent pixels from 4-bit nibbles.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_incr_point(i82786_t *dev)
{
    static const int8_t delta_lut[4] = { 0, 1, -1, 0 };
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    uint16_t lo    = gp_fetch16(dev);
    uint16_t hi    = gp_fetch16(dev);
    uint16_t count = gp_fetch16(dev);
    uint32_t addr  = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);

    c->tex_bit = 0;
    for (uint16_t i = 0; i < count; i++) {
        uint16_t word = gp_vram_read16(dev, addr + (uint32_t)(i >> 2) * 2u);
        int      sh   = 12 - (int)(i & 3u) * 4;
        uint8_t  nib  = (uint8_t)((word >> sh) & 0x0Fu);
        c->gcpp_x += delta_lut[(nib >> 2) & 3u];
        c->gcpp_y += delta_lut[nib & 3u];
        gp_plot_textured(dev, c->gcpp_x, c->gcpp_y);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_char
// Description: Execute CHAR_O/T/RVO/RVT (A6h..A9h): render a character string from the active
//              character set (34-byte descriptor blocks) into the active bitmap.
// Parameter:   i82786_t *dev                           device state
//              uint8_t op                              opcode (A6h=O, A7h=T, A8h=RVO, A9h=RVT)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_char(i82786_t *dev, uint8_t op)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    uint16_t str_lo = gp_fetch16(dev);
    uint16_t str_hi = gp_fetch16(dev);
    uint16_t count  = gp_fetch16(dev);
    uint32_t str_a  = ((uint32_t)(str_hi & 0x003Fu) << 16) | (uint32_t)(str_lo & 0xFFFEu);
    int      transp = (op & 0x01u) ? 1 : 0;
    int      rev    = (op == 0xA8u || op == 0xA9u) ? 1 : 0;
    uint8_t  fg     = (uint8_t)(c->fg_color & 0xFFu);
    uint8_t  bg     = (uint8_t)(c->bg_color & 0xFFu);

    dev->gp_cnt = count;
    for (uint16_t i = 0; i < count; i++) {
        uint32_t desc_a;
        if (c->charset_word) {
            /* Word Mode (0Ah): string contains 16-bit word offsets from charset_base (Manual 2-46) */
            uint16_t word_off = gp_vram_read16(dev, str_a + (uint32_t)i * 2u);
            desc_a = c->charset_base + ((uint32_t)word_off << 1);
        } else {
            /* Byte Mode (0Bh): string contains 8-bit indices into 16-bit offset table at base */
            uint16_t w        = gp_vram_read16(dev, str_a + (uint32_t)(i >> 1) * 2u);
            uint8_t  ch_code  = (uint8_t)((i & 1u) ? (w & 0x00FFu) : (w >> 8));
            uint16_t word_off = gp_vram_read16(dev, c->charset_base + ((uint32_t)ch_code << 1));
            desc_a = c->charset_base + ((uint32_t)word_off << 1);
        }

        /* Character Descriptor Block: 1 header word + ch row pattern words (Manual Fig. 2-25) */
        uint16_t hdr = gp_vram_read16(dev, desc_a);
        if (hdr & 0x0080u) {
            /* Character Trap bit T in descriptor header */
            gp_set_exception(dev, I82786_GSTAT_GCTP);
            return;
        }
        uint32_t cw = (uint32_t)((hdr >> 8) & 0x0Fu) + 1u;
        uint32_t ch = (uint32_t)(hdr & 0x0Fu) + 1u;

        for (uint32_t row = 0; row < ch; row++) {
            uint16_t pat = gp_vram_read16(dev, desc_a + 2u + row * 2u);
            for (uint32_t col = 0; col < cw; col++) {
                /* Bit (cw - 1 - col) is leftmost pixel of glyph row (Manual Fig. 2-26) */
                int bit = (pat & (uint16_t)(1u << (cw - 1u - col))) ? 1 : 0;
                int32_t px = c->gcpp_x + (int32_t)col;
                int32_t py = c->gcpp_y + (int32_t)row;
                if (!rev) {
                    if (bit)           bm_write_pixel(dev, px, py, fg, 1);
                    else if (!transp)  bm_write_pixel(dev, px, py, bg, 1);
                } else {
                    if (!bit)          bm_write_pixel(dev, px, py, fg, 1);
                    else if (!transp)  bm_write_pixel(dev, px, py, bg, 1);
                }
            }
        }
        /* S bit (bit 15): 0 = advance GCPP by (W - 1) + char_space (space=1 -> adjacent W px) */
        if (!(hdr & 0x8000u))
            c->gcpp_x += (int32_t)(cw - 1u) + (int32_t)c->char_space;
        dev->gp_cnt--;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_exec_load_dump_reg
// Description: Execute LOAD_REG (34h) or DUMP_REG (29h) for GP Control Registers.
// Parameter:   i82786_t *dev                           device state
//              int is_load                             1 = LOAD_REG, 0 = DUMP_REG
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_exec_load_dump_reg(i82786_t *dev, int is_load)
{
    uint16_t addr_lo = gp_fetch16(dev);
    uint16_t addr_hi = gp_fetch16(dev);
    uint16_t reg_id  = gp_fetch16(dev);
    uint32_t addr    = ((uint32_t)(addr_hi & 0x003Fu) << 16) | (uint32_t)(addr_lo & 0xFFFEu);

    switch (reg_id) {
    case GP_REGID_GPOEM:
        if (is_load) dev->gp_poem = gp_vram_read16(dev, addr) & 0x003Fu;
        else         gp_vram_write16(dev, addr, dev->gp_poem);
        break;
    case GP_REGID_GIMR:
        if (is_load) {
            dev->gp_imr = gp_vram_read16(dev, addr) & 0x00FFu;
            i82786_update_irq_bits(dev);
        } else {
            gp_vram_write16(dev, addr, dev->gp_imr);
        }
        break;
    case GP_REGID_GSP:
        if (is_load) {
            uint16_t lo = gp_vram_read16(dev, addr);
            uint16_t hi = gp_vram_read16(dev, addr + 2u);
            dev->gp_sp = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        } else {
            gp_vram_write16(dev, addr,      (uint16_t)(dev->gp_sp & 0xFFFEu));
            gp_vram_write16(dev, addr + 2u, (uint16_t)((dev->gp_sp >> 16) & 0x003Fu));
        }
        break;
    case GP_REGID_GCNT:
        if (is_load) dev->gp_cnt = gp_vram_read16(dev, addr);
        else         gp_vram_write16(dev, addr, dev->gp_cnt);
        break;
    default:
        break;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    gp_execute_one
// Description: Fetch and execute a single GP command at GCIP.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void gp_execute_one(i82786_t *dev)
{
    i82786_gp_ctx_t *c = &dev->gp_ctx;
    uint16_t cmd  = gp_fetch16(dev);
    uint8_t  op   = (uint8_t)(cmd >> 8);
    int      gecl = (cmd & I82786_GP_GECL) ? 1 : 0;

    if (gecl && op == 0x00u) {
        /* Pure GP_HALT (0x0001) */
        gp_enter_poll(dev);
        return;
    }

    switch (op) {
    case I82786_GP_OP_NOP:
        break;

    case I82786_GP_OP_LINK: {
        uint16_t lo = gp_fetch16(dev);
        uint16_t hi = gp_fetch16(dev);
        dev->gp_ip = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        break;
    }

    case I82786_GP_OP_CALL: {
        uint16_t lo = gp_fetch16(dev);
        uint16_t hi = gp_fetch16(dev);
        dev->gp_sp = (dev->gp_sp - 4u) & 0x3FFFFEu;
        gp_vram_write16(dev, dev->gp_sp,      (uint16_t)(dev->gp_ip & 0xFFFEu));
        gp_vram_write16(dev, dev->gp_sp + 2u, (uint16_t)((dev->gp_ip >> 16) & 0x003Fu));
        dev->gp_ip = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        break;
    }

    case I82786_GP_OP_RETURN: {
        uint16_t lo = gp_vram_read16(dev, dev->gp_sp);
        uint16_t hi = gp_vram_read16(dev, dev->gp_sp + 2u);
        dev->gp_sp = (dev->gp_sp + 4u) & 0x3FFFFEu;
        dev->gp_ip = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        break;
    }

    case I82786_GP_OP_INTR_GEN:
        gp_set_exception(dev, I82786_GSTAT_GINT);
        break;

    case I82786_GP_OP_LOAD_REG:
        gp_exec_load_dump_reg(dev, 1);
        break;

    case I82786_GP_OP_DUMP_REG:
        gp_exec_load_dump_reg(dev, 0);
        break;

    case I82786_GP_OP_DEF_BITMAP: {
        uint16_t lo   = gp_fetch16(dev);
        uint16_t hi   = gp_fetch16(dev);
        uint16_t xmax = gp_fetch16(dev);
        uint16_t ymax = gp_fetch16(dev);
        uint16_t bpp  = gp_fetch16(dev);
        if ((bpp != 1u && bpp != 2u && bpp != 4u && bpp != 8u) ||
            xmax > 32767u || (int16_t)ymax < 0) {
            gp_set_exception(dev, I82786_GSTAT_GIBMD);
            break;
        }
        c->bm_base   = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        c->bm_xmax   = xmax;
        c->bm_ymax   = ymax;
        c->bm_bpp    = (uint8_t)bpp;
        c->bm_stride = bm_stride_bytes(xmax, (uint8_t)bpp);
        c->clip_xmin = 0;
        c->clip_ymin = 0;
        c->clip_xmax = (int32_t)xmax;
        c->clip_ymax = (int32_t)ymax;
        c->gcpp_x    = 0;
        c->gcpp_y    = 0;
        break;
    }

    case I82786_GP_OP_DEF_CLIP: {
        c->clip_xmin = (int16_t)gp_fetch16(dev);
        c->clip_ymin = (int16_t)gp_fetch16(dev);
        c->clip_xmax = (int16_t)gp_fetch16(dev);
        c->clip_ymax = (int16_t)gp_fetch16(dev);
        break;
    }

    case I82786_GP_OP_DEF_COLORS:
        c->fg_color = gp_fetch16(dev);
        c->bg_color = gp_fetch16(dev);
        break;

    case I82786_GP_OP_DEF_LOG_OP:
        c->color_mask = gp_fetch16(dev);
        c->log_op     = (uint8_t)(gp_fetch16(dev) & 0x0Fu);
        break;

    case I82786_GP_OP_TEX_O:
    case I82786_GP_OP_TEX_T:
        c->texture    = gp_fetch16(dev);
        c->tex_transp = (op == I82786_GP_OP_TEX_T) ? 1u : 0u;
        c->tex_bit    = 0;
        break;

    case I82786_GP_OP_CHARSET_W:
    case I82786_GP_OP_CHARSET_B: {
        uint16_t lo = gp_fetch16(dev);
        uint16_t hi = gp_fetch16(dev);
        c->charset_base = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        c->charset_word = (op == I82786_GP_OP_CHARSET_W) ? 1u : 0u;
        break;
    }

    case I82786_GP_OP_DEF_CSPACE:
        c->char_space = (int16_t)gp_fetch16(dev);
        break;

    case I82786_GP_OP_DEF_CORIENT:
        c->char_orient = gp_fetch16(dev);
        break;

    case I82786_GP_OP_ENTER_PICK:
        c->pick_mode = 1;
        dev->gp_status &= (uint16_t)~I82786_GSTAT_GPSC;
        break;

    case I82786_GP_OP_EXIT_PICK:
        c->pick_mode = 0;
        break;

    case I82786_GP_OP_ABS_MOV:
        c->gcpp_x = (int16_t)gp_fetch16(dev);
        c->gcpp_y = (int16_t)gp_fetch16(dev);
        break;

    case I82786_GP_OP_REL_MOV:
        c->gcpp_x += (int16_t)gp_fetch16(dev);
        c->gcpp_y += (int16_t)gp_fetch16(dev);
        break;

    case I82786_GP_OP_POINT: {
        int16_t dx = (int16_t)gp_fetch16(dev);
        int16_t dy = (int16_t)gp_fetch16(dev);
        c->gcpp_x += dx;
        c->gcpp_y += dy;
        bm_write_pixel(dev, c->gcpp_x, c->gcpp_y, (uint8_t)(c->fg_color & 0xFFu), 0);
        break;
    }

    case I82786_GP_OP_LINE:
    case I82786_GP_OP_LINE_OE: {
        int16_t dx = (int16_t)gp_fetch16(dev);
        int16_t dy = (int16_t)gp_fetch16(dev);
        int32_t x1 = c->gcpp_x + dx;
        int32_t y1 = c->gcpp_y + dy;
        c->tex_bit = 0;
        gp_draw_line_seg(dev, c->gcpp_x, c->gcpp_y, x1, y1,
                         (op == I82786_GP_OP_LINE) ? 1 : 0);
        c->gcpp_x = x1;
        c->gcpp_y = y1;
        break;
    }

    case I82786_GP_OP_RECT: {
        int16_t dx = (int16_t)gp_fetch16(dev);
        int16_t dy = (int16_t)gp_fetch16(dev);
        int32_t x0 = c->gcpp_x;
        int32_t y0 = c->gcpp_y;
        int32_t x1 = x0 + dx;
        int32_t y1 = y0 + dy;
        c->tex_bit = 0;
        if (dx == 0 && dy == 0) {
            gp_plot_textured(dev, x0, y0);
        } else {
            gp_draw_line_seg(dev, x0, y0, x1, y0, 0);
            gp_draw_line_seg(dev, x1, y0, x1, y1, 0);
            gp_draw_line_seg(dev, x1, y1, x0, y1, 0);
            gp_draw_line_seg(dev, x0, y1, x0, y0, 0);
        }
        c->gcpp_x = x1;
        c->gcpp_y = y0;
        break;
    }

    case I82786_GP_OP_BIT_BLT: {
        int16_t sx = (int16_t)gp_fetch16(dev);
        int16_t sy = (int16_t)gp_fetch16(dev);
        int16_t dx = (int16_t)gp_fetch16(dev);
        int16_t dy = (int16_t)gp_fetch16(dev);
        gp_exec_bitblt(dev, c->bm_base, c->bm_xmax, sx, sy, dx, dy);
        break;
    }

    case I82786_GP_OP_BIT_BLT_M: {
        uint16_t lo       = gp_fetch16(dev);
        uint16_t hi       = gp_fetch16(dev);
        uint16_t src_xmax = gp_fetch16(dev);
        (void)gp_fetch16(dev); /* src_ymax */
        int16_t  sx       = (int16_t)gp_fetch16(dev);
        int16_t  sy       = (int16_t)gp_fetch16(dev);
        int16_t  dx       = (int16_t)gp_fetch16(dev);
        int16_t  dy       = (int16_t)gp_fetch16(dev);
        uint32_t src_base = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        gp_exec_bitblt(dev, src_base, src_xmax, sx, sy, dx, dy);
        break;
    }

    case I82786_GP_OP_BIT_BLT_E:
    case I82786_GP_OP_BIT_BLT_T:
    case 0xD6u: /* BITBLT_ERO */
    case 0xD7u: /* BITBLT_ERT */
        gp_exec_ebitblt(dev, op);
        break;

    case I82786_GP_OP_CIRCLE: {
        int16_t radius = (int16_t)gp_fetch16(dev);
        gp_draw_circle_or_arc(dev, radius, 0, 0, 0, 0, 0);
        break;
    }

    case I82786_GP_OP_ARC_EX:
    case I82786_GP_OP_ARC_IN: {
        int16_t dxmin  = (int16_t)gp_fetch16(dev);
        int16_t dymin  = (int16_t)gp_fetch16(dev);
        int16_t dxmax  = (int16_t)gp_fetch16(dev);
        int16_t dymax  = (int16_t)gp_fetch16(dev);
        int16_t radius = (int16_t)gp_fetch16(dev);
        int     mode   = (op == I82786_GP_OP_ARC_IN) ? 1 : 2;
        gp_draw_circle_or_arc(dev, radius, mode,
                              c->gcpp_x + dxmin, c->gcpp_y + dymin,
                              c->gcpp_x + dxmax, c->gcpp_y + dymax);
        break;
    }

    case I82786_GP_OP_POLYGON:
        gp_exec_poly(dev, 1);
        break;

    case I82786_GP_OP_POLYLINE:
        gp_exec_poly(dev, 0);
        break;

    case I82786_GP_OP_INCR_POINT:
        gp_exec_incr_point(dev);
        break;

    case I82786_GP_OP_CHAR_O:
    case I82786_GP_OP_CHAR_T:
    case 0xA8u: /* CHAR_RV_OPAQUE */
    case 0xA9u: /* CHAR_RV_TRANSPARENT */
        gp_exec_char(dev, op);
        break;

    case I82786_GP_OP_SCAN_LINES: {
        uint16_t lo    = gp_fetch16(dev);
        uint16_t hi    = gp_fetch16(dev);
        uint16_t count = gp_fetch16(dev);
        uint32_t addr  = ((uint32_t)(hi & 0x003Fu) << 16) | (uint32_t)(lo & 0xFFFEu);
        for (uint16_t i = 0; i < count; i++) {
            int16_t dx     = (int16_t)gp_vram_read16(dev, addr + (uint32_t)i * 6u + 0u);
            int16_t dy     = (int16_t)gp_vram_read16(dev, addr + (uint32_t)i * 6u + 2u);
            int16_t deltax = (int16_t)gp_vram_read16(dev, addr + (uint32_t)i * 6u + 4u);
            c->gcpp_x += dx;
            c->gcpp_y += dy;
            int32_t x0 = c->gcpp_x;
            int32_t x1 = x0 + deltax;
            int32_t step = (x0 <= x1) ? 1 : -1;
            for (int32_t x = x0; ; x += step) {
                /* Texture aligned to bitmap X coordinate (Manual Section 2.10.33) */
                c->tex_bit = (uint8_t)(x & 15);
                gp_plot_textured(dev, x, c->gcpp_y);
                if (x == x1)
                    break;
            }
        }
        break;
    }

    default:
        gp_set_exception(dev, I82786_GSTAT_GRCD);
        return;
    }

    if (gecl)
        gp_enter_poll(dev);
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_gp_trigger
// Description: Trigger GP execution when the host writes GR0 with GECL = 0.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_gp_trigger(i82786_t *dev)
{
    if (!dev || (dev->gp_opcode & I82786_GP_GECL))
        return;

    uint8_t op = (uint8_t)(dev->gp_opcode >> 8);
    if (op == I82786_GP_OP_LINK) {
        dev->gp_ip = ((uint32_t)(dev->gp_param2 & 0x003Fu) << 16) |
                     (uint32_t)(dev->gp_param1 & 0xFFFEu);
        dev->gp_status &= (uint16_t)~I82786_GSTAT_GPOLL;
        i82786_update_irq_bits(dev);
    } else if (op == I82786_GP_OP_NOP) {
        dev->gp_status |= I82786_GSTAT_GPOLL;
        i82786_update_irq_bits(dev);
    } else {
        gp_set_exception(dev, I82786_GSTAT_GRCD);
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_gp_step
// Description: Execute up to max_cmds commands from the GP command queue while GPOLL == 0.
// Parameter:   i82786_t *dev                           device state
//              uint32_t max_cmds                       maximum commands to execute (0 = until halt)
// Return:      uint32_t                                number of commands executed
//-------------------------------------------------------------------------------------------------
uint32_t i82786_gp_step(i82786_t *dev, uint32_t max_cmds)
{
    if (!dev)
        return 0;

    uint32_t limit = (max_cmds == 0u) ? GP_MAX_SAFE_CMDS : max_cmds;
    uint32_t done  = 0;

    while (done < limit && !(dev->gp_status & I82786_GSTAT_GPOLL)) {
        gp_execute_one(dev);
        done++;
    }
    return done;
}
