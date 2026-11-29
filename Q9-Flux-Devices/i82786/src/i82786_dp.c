//-------------------------------------------------------------------------------------------------
// File:        i82786_dp.c
//
// Description: Display Processor (DP) strip and tile descriptor compositor for the Intel A82786.
//              Walks the VRAM strip descriptor list, composes up to 16 tiles per strip (1/2/4/8
//              bpp with pad bits, PC byte swap, field tiles, C-bit fill, 1-px TBLR borders,
//              ZoomX/ZoomY, optional software cursor), and tracks exact min/max X/Y dirty bounds.
// Owner:       afoe / ida
// Version:     0.31
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.20| Initial Version: strip/tile compositor, borders, zoom, min/max dirty     | ida
// 26-11-27| 0.30| Align file header format with Q9-Forge repo standard                     | ida
// 26-11-27| 0.31| Complete function headers (Parameter/Return) and English code comments   | ida
//---------+-----+--------------------------------------------------------------------------+------

#include "i82786.h"
#include <string.h>

//-------------------------------------------------------------------------------------------------
// Decoded tile descriptor entry for one horizontal strip pass
//-------------------------------------------------------------------------------------------------
typedef struct {
    uint16_t bm_width;      /* Bitmap row stride in bytes (even)                                */
    uint32_t mem_addr;      /* 22-bit tile start address in VRAM                                */
    uint8_t  bpp;           /* Bits per pixel (1, 2, 4, or 8)                                   */
    uint8_t  start_bit;     /* Bit position (15..0) of first pixel in first word                */
    uint8_t  stop_bit;      /* Bit position (15..0) of last bit of last pixel in last word      */
    uint16_t field_pixels;  /* Pixel width when F (field) bit is set                            */
    uint16_t fetch_words;   /* Number of 16-bit words per scanline ((FetchCount / 2) + 1)       */
    uint16_t flags;         /* TBLR border bits, WSt, PC mode, Zoom (Z), Field (F)              */
} dp_tile_t;

//-------------------------------------------------------------------------------------------------
// Function:    dp_vram_read16
// Description: Read a 16-bit word from graphics VRAM at an even 22-bit byte address.
// Parameter:   const i82786_t *dev                     device state
//              uint32_t addr                           22-bit VRAM byte address
// Return:      uint16_t                                16-bit word value (0 if out of range)
//-------------------------------------------------------------------------------------------------
static uint16_t dp_vram_read16(const i82786_t *dev, uint32_t addr)
{
    addr &= 0x3FFFFEu;
    if (addr + 1u >= dev->vram_size)
        return 0;
    return (uint16_t)(((uint16_t)dev->vram[addr] << 8) | dev->vram[addr + 1u]);
}

//-------------------------------------------------------------------------------------------------
// Function:    put_pixel_dirty
// Description: Store an 8-bit CLUT pixel index in the scanout buffer and expand the min/max
//              dirty bounding box whenever the pixel value changed (or force_dirty is set).
// Parameter:   uint8_t *out_buf                        8-bpp output scanout buffer
//              uint32_t width                          display width in pixels
//              uint32_t x                              pixel X coordinate
//              uint32_t y                              pixel Y coordinate
//              uint8_t color                           8-bit CLUT pixel index
//              int force_dirty                         1 on first frame to mark all pixels dirty
//              i82786_dirty_rect_t *dirty              accumulated dirty bounding box
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static inline void put_pixel_dirty(uint8_t *out_buf, uint32_t width, uint32_t x, uint32_t y,
                                   uint8_t color, int force_dirty, i82786_dirty_rect_t *dirty)
{
    uint32_t idx = y * width + x;
    if (force_dirty || out_buf[idx] != color) {
        out_buf[idx] = color;
        if (!dirty->valid) {
            dirty->min_x = (int)x;
            dirty->max_x = (int)x;
            dirty->min_y = (int)y;
            dirty->max_y = (int)y;
            dirty->valid = 1;
        } else {
            if ((int)x < dirty->min_x) dirty->min_x = (int)x;
            if ((int)x > dirty->max_x) dirty->max_x = (int)x;
            if ((int)y < dirty->min_y) dirty->min_y = (int)y;
            if ((int)y > dirty->max_y) dirty->max_y = (int)y;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    expand_bpp_pixel
// Description: Expand a 1/2/4/8-bpp pixel value to an 8-bit CLUT index by prepending the
//              corresponding DCB pad bits (1BppPad, 2BppPad, or 4BppPad).
// Parameter:   const i82786_t *dev                     device state
//              uint8_t raw                             raw pixel bits right-justified
//              uint8_t bpp                             bits per pixel (1, 2, 4, or 8)
// Return:      uint8_t                                 8-bit CLUT index
//-------------------------------------------------------------------------------------------------
static uint8_t expand_bpp_pixel(const i82786_t *dev, uint8_t raw, uint8_t bpp)
{
    switch (bpp) {
    case 1u: return (uint8_t)((dev->dcb[I82786_DCB_PAD_1BPP] & 0xFEu) | (raw & 0x01u));
    case 2u: return (uint8_t)((dev->dcb[I82786_DCB_PAD_2BPP] & 0xFCu) | (raw & 0x03u));
    case 4u: return (uint8_t)((dev->dcb[I82786_DCB_PAD_4BPP] & 0xF0u) | (raw & 0x0Fu));
    default: return raw;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    overlay_sw_cursor
// Description: Draw the hardware cursor (8x8, 16x16 block, or full-screen crosshair) directly
//              into the scanout buffer when cfg.sw_cursor fallback mode is enabled.
// Parameter:   const i82786_t *dev                     device state
//              uint8_t *out_buf                        8-bpp output scanout buffer
//              uint32_t width                          display width in pixels
//              uint32_t height                         display height in pixels
//              int force_dirty                         1 on first frame
//              i82786_dirty_rect_t *dirty              accumulated dirty bounding box
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void overlay_sw_cursor(const i82786_t *dev, uint8_t *out_buf, uint32_t width,
                              uint32_t height, int force_dirty, i82786_dirty_rect_t *dirty)
{
    if (!dev->cfg.sw_cursor || !dev->cursor.enabled)
        return;

    uint16_t mode    = dev->cursor.mode;
    uint8_t  csr_col = (uint8_t)((mode & 0x00FFu) & dev->clut_mask);
    int      transp  = (mode & I82786_CSR_TRANSPARENT) ? 1 : 0;
    uint8_t  bg_col  = (uint8_t)((dev->dcb[I82786_DCB_FLD_COLOR] & 0xFFu) & dev->clut_mask);

    /* Crosshair mode: 1-px horizontal and vertical lines intersecting at (csr_x, csr_y) */
    if (mode & I82786_CSR_CROSSHAIR) {
        if (dev->cursor.y < height) {
            for (uint32_t x = 0; x < width; x++)
                put_pixel_dirty(out_buf, width, x, dev->cursor.y, csr_col, force_dirty, dirty);
        }
        if (dev->cursor.x < width) {
            for (uint32_t y = 0; y < height; y++)
                put_pixel_dirty(out_buf, width, dev->cursor.x, y, csr_col, force_dirty, dirty);
        }
        return;
    }

    /* Block cursor mode: 8x8 or 16x16 bitmap with top-left hot spot */
    uint32_t dim = (mode & I82786_CSR_SIZE_16) ? 16u : 8u;
    for (uint32_t cy = 0; cy < dim; cy++) {
        uint32_t sy = (uint32_t)dev->cursor.y + cy;
        if (sy >= height)
            break;
        uint16_t row_bits = dev->cursor.pattern[cy];
        for (uint32_t cx = 0; cx < dim; cx++) {
            uint32_t sx = (uint32_t)dev->cursor.x + cx;
            if (sx >= width)
                break;
            int bit = (row_bits & (uint16_t)(0x8000u >> cx)) ? 1 : 0;
            if (bit)
                put_pixel_dirty(out_buf, width, sx, sy, csr_col, force_dirty, dirty);
            else if (!transp)
                put_pixel_dirty(out_buf, width, sx, sy, bg_col, force_dirty, dirty);
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_get_display_size
// Description: Compute the active display dimensions from DCB HFldStrt/HFldStp and
//              VFldStrt/VFldStp registers.
// Parameter:   const i82786_t *dev                     device state
//              uint32_t *width                         output width in pixels (may be NULL)
//              uint32_t *height                        output height in pixels (may be NULL)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_get_display_size(const i82786_t *dev, uint32_t *width, uint32_t *height)
{
    uint32_t w = 0;
    uint32_t h = 0;

    if (dev) {
        uint16_t hs = dev->dcb[I82786_DCB_HFLD_STRT];
        uint16_t he = dev->dcb[I82786_DCB_HFLD_STP];
        uint16_t vs = dev->dcb[I82786_DCB_VFLD_STRT];
        uint16_t ve = dev->dcb[I82786_DCB_VFLD_STP];
        if (he > hs)
            w = (uint32_t)(he - hs);
        if (ve > vs)
            h = (uint32_t)(ve - vs);
    }
    if (width)  *width  = w;
    if (height) *height = h;
}

//-------------------------------------------------------------------------------------------------
// Function:    render_tile_line
// Description: Render one horizontal scanline of a single tile descriptor into out_buf,
//              handling field tiles, 1/2/4/8 bpp extraction, PC byte swap, zoom, and TBLR
//              1-pixel borders.
// Parameter:   const i82786_t *dev                     device state
//              const dp_tile_t *t                      decoded tile descriptor
//              uint32_t x_start                        starting screen X coordinate
//              uint32_t y_screen                       current screen Y coordinate
//              uint32_t line_in_strip                  0-based scanline index within strip
//              uint32_t strip_lines                    total scanlines in strip
//              uint32_t width                          display width in pixels
//              uint8_t fld_col                         masked background/field color
//              uint8_t bdr_col                         masked border color
//              uint8_t clut_mask                       CLUT pixel read mask
//              uint8_t zoom_x                          DCB ZoomX factor minus 1
//              uint8_t zoom_y                          DCB ZoomY factor minus 1
//              uint8_t *out_buf                        8-bpp output scanout buffer
//              int force_dirty                         1 on first frame
//              i82786_dirty_rect_t *dirty              accumulated dirty bounding box
// Return:      uint32_t                                updated screen X position after tile
//-------------------------------------------------------------------------------------------------
static uint32_t render_tile_line(const i82786_t *dev, const dp_tile_t *t, uint32_t x_start,
                                 uint32_t y_screen, uint32_t line_in_strip, uint32_t strip_lines,
                                 uint32_t width, uint8_t fld_col, uint8_t bdr_col,
                                 uint8_t clut_mask, uint8_t zoom_x, uint8_t zoom_y,
                                 uint8_t *out_buf, int force_dirty, i82786_dirty_rect_t *dirty)
{
    int bdr_t  = ((t->flags & I82786_TILE_BORDER_T) && line_in_strip == 0u);
    int bdr_b  = ((t->flags & I82786_TILE_BORDER_B) && line_in_strip + 1u == strip_lines);
    int bdr_l  = (t->flags & I82786_TILE_BORDER_L) ? 1 : 0;
    int bdr_r  = (t->flags & I82786_TILE_BORDER_R) ? 1 : 0;
    uint32_t x = x_start;

    /* Field tile (F == 1): solid background color with optional borders */
    if (t->flags & I82786_TILE_FIELD) {
        uint32_t count = t->field_pixels;
        for (uint32_t i = 0; i < count && x < width; i++, x++) {
            int is_bdr = bdr_t || bdr_b || (bdr_l && i == 0u) || (bdr_r && i + 1u == count);
            put_pixel_dirty(out_buf, width, x, y_screen,
                            is_bdr ? bdr_col : fld_col, force_dirty, dirty);
        }
        return x;
    }

    uint8_t bpp = t->bpp;
    if (bpp != 1u && bpp != 2u && bpp != 4u && bpp != 8u)
        return x;

    uint32_t zx       = (t->flags & I82786_TILE_ZOOM) ? (uint32_t)zoom_x + 1u : 1u;
    uint32_t zy       = (t->flags & I82786_TILE_ZOOM) ? (uint32_t)zoom_y + 1u : 1u;
    uint32_t src_row  = line_in_strip / zy;
    uint32_t row_addr = t->mem_addr + src_row * (uint32_t)t->bm_width;
    uint8_t  pc_mode  = (uint8_t)((t->flags >> 2) & 0x03u);
    uint8_t  pix_mask = (uint8_t)((1u << bpp) - 1u);

    /* Compute total output width only when right border (R) is enabled */
    uint32_t total_out_px = 0;
    if (bdr_r) {
        for (uint32_t w = 0; w < t->fetch_words; w++) {
            int hi = (w == 0u) ? (int)t->start_bit : 15;
            int lo = (w + 1u == t->fetch_words) ? (int)t->stop_bit : 0;
            if (hi >= lo)
                total_out_px += (uint32_t)((hi - lo + 1) / (int)bpp) * zx;
        }
    }

    /* Fetch words left-to-right and unpack pixels MSB-left (bit 15 -> bit 0) */
    uint32_t out_idx = 0;
    for (uint32_t w = 0; w < t->fetch_words && x < width; w++) {
        uint16_t word = dp_vram_read16(dev, row_addr + w * 2u);
        if (pc_mode != 0u)
            word = (uint16_t)((word << 8) | (word >> 8)); /* IBM PC swapped byte format */

        int hi = (w == 0u) ? (int)t->start_bit : 15;
        int lo = (w + 1u == t->fetch_words) ? (int)t->stop_bit : 0;

        for (int bit = hi; bit >= lo && x < width; bit -= (int)bpp) {
            int shift = bit - (int)bpp + 1;
            if (shift < 0)
                break;
            uint8_t raw = (uint8_t)((word >> shift) & pix_mask);
            uint8_t col = (uint8_t)(expand_bpp_pixel(dev, raw, bpp) & clut_mask);

            for (uint32_t z = 0; z < zx && x < width; z++, x++, out_idx++) {
                int is_bdr = bdr_t || bdr_b ||
                             (bdr_l && out_idx == 0u) ||
                             (bdr_r && out_idx + 1u == total_out_px);
                put_pixel_dirty(out_buf, width, x, y_screen,
                                is_bdr ? bdr_col : col, force_dirty, dirty);
            }
        }
    }
    return x;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dp_render
// Description: Compose the active Display Processor strip/tile descriptor list from VRAM into
//              the 8-bpp scanout bitmap and compute the tight min/max dirty bounding box.
// Parameter:   i82786_t *dev                           device state
//              uint8_t *out_buf                        caller-owned 8-bpp scanout buffer
//              uint32_t out_cap                        capacity of out_buf in bytes
//              i82786_dirty_rect_t *dirty              output dirty bounding box
// Return:      int                                     0 on success, -1 if buffer invalid/small
//-------------------------------------------------------------------------------------------------
int i82786_dp_render(i82786_t *dev, uint8_t *out_buf, uint32_t out_cap,
                     i82786_dirty_rect_t *dirty)
{
    if (!dev || !out_buf || !dirty)
        return -1;

    dirty->min_x = 0;
    dirty->min_y = 0;
    dirty->max_x = 0;
    dirty->max_y = 0;
    dirty->valid = 0;

    uint32_t width  = 0;
    uint32_t height = 0;
    i82786_get_display_size(dev, &width, &height);
    if (width == 0u || height == 0u || width * height > out_cap)
        return -1;

    /* Fast path: nothing changed since previous frame */
    if (!dev->display_dirty && !dev->first_frame)
        return 0;

    int     force_dirty = dev->first_frame;
    uint8_t clut_mask   = dev->clut_mask;
    uint8_t fld_col     = (uint8_t)((dev->dcb[I82786_DCB_FLD_COLOR] & 0xFFu) & clut_mask);
    uint8_t bdr_col     = (uint8_t)((dev->dcb[I82786_DCB_BDR_COLOR] & 0xFFu) & clut_mask);
    uint8_t zoom_x      = (uint8_t)(dev->dcb[I82786_DCB_ZOOM] & 0x0Fu);
    uint8_t zoom_y      = (uint8_t)((dev->dcb[I82786_DCB_ZOOM] >> 8) & 0x0Fu);

    /* Display disabled: fill screen with Default Video register color */
    if (!(dev->dcb[I82786_DCB_VSTAT] & I82786_VSTAT_DSPON)) {
        uint8_t def_col = (uint8_t)((dev->dp_defvid & 0xFFu) & clut_mask);
        for (uint32_t y = 0; y < height; y++) {
            for (uint32_t x = 0; x < width; x++)
                put_pixel_dirty(out_buf, width, x, y, def_col, force_dirty, dirty);
        }
        dev->display_dirty = 0;
        dev->first_frame   = 0;
        return 0;
    }

    /* Walk linked list of Strip Descriptors starting at DCB DscPtr */
    uint32_t strip_addr   = ((uint32_t)(dev->dcb[I82786_DCB_DSC_PTR_H] & 0x003Fu) << 16) |
                            (uint32_t)(dev->dcb[I82786_DCB_DSC_PTR_L] & 0xFFFEu);
    uint32_t y            = 0;
    uint32_t guard        = 0; /* Cycle guard against corrupt strip chains */
    int      fill_rest_bg = 0;

    while (y < height && guard < height) {
        guard++;
        uint16_t h_lines   = dp_vram_read16(dev, strip_addr + 0u);
        uint16_t h_link_lo = dp_vram_read16(dev, strip_addr + 2u);
        uint16_t h_link_hi = dp_vram_read16(dev, strip_addr + 4u);
        uint16_t h_tiles   = dp_vram_read16(dev, strip_addr + 6u);

        uint32_t strip_lines = (uint32_t)(h_lines & 0x0FFFu) + 1u;
        uint32_t num_tiles   = (uint32_t)(h_tiles & 0x000Fu) + 1u;
        int      c_bit       = (h_tiles & I82786_STRIP_C_BIT) ? 1 : 0;

        /* Decode all Tile Descriptors for this strip once */
        dp_tile_t tiles[I82786_STRIP_MAX_TILES];
        uint32_t  t_base = strip_addr + 8u;
        for (uint32_t i = 0; i < num_tiles; i++) {
            uint16_t w0 = dp_vram_read16(dev, t_base + i * 12u + 0u);
            uint16_t w1 = dp_vram_read16(dev, t_base + i * 12u + 2u);
            uint16_t w2 = dp_vram_read16(dev, t_base + i * 12u + 4u);
            uint16_t w3 = dp_vram_read16(dev, t_base + i * 12u + 6u);
            uint16_t w4 = dp_vram_read16(dev, t_base + i * 12u + 8u);
            uint16_t w5 = dp_vram_read16(dev, t_base + i * 12u + 10u);

            tiles[i].bm_width     = (uint16_t)(w0 & 0xFFFEu);
            tiles[i].mem_addr     = ((uint32_t)(w2 & 0x003Fu) << 16) | (uint32_t)(w1 & 0xFFFEu);
            tiles[i].bpp          = (uint8_t)((w3 >> 8) & 0x0Fu);
            tiles[i].start_bit    = (uint8_t)((w3 >> 4) & 0x0Fu);
            tiles[i].stop_bit     = (uint8_t)(w3 & 0x0Fu);
            tiles[i].field_pixels = (uint16_t)((w3 & 0x0FFFu) + 1u);
            tiles[i].fetch_words  = (uint16_t)(((w4 & 0x0FFEu) / 2u) + 1u);
            tiles[i].flags        = w5;
        }

        /* Compose each scanline of this strip */
        for (uint32_t ls = 0; ls < strip_lines && y < height; ls++, y++) {
            uint32_t x = 0;
            for (uint32_t i = 0; i < num_tiles && x < width; i++) {
                x = render_tile_line(dev, &tiles[i], x, y, ls, strip_lines, width,
                                     fld_col, bdr_col, clut_mask, zoom_x, zoom_y,
                                     out_buf, force_dirty, dirty);
            }
            /* Pad remainder of scanline with background color */
            for (; x < width; x++)
                put_pixel_dirty(out_buf, width, x, y, fld_col, force_dirty, dirty);
        }

        if (c_bit) {
            fill_rest_bg = 1;
            break;
        }
        uint32_t next_addr = ((uint32_t)(h_link_hi & 0x003Fu) << 16) |
                             (uint32_t)(h_link_lo & 0xFFFEu);
        if (next_addr == 0u || next_addr == strip_addr) {
            fill_rest_bg = 1;
            break;
        }
        strip_addr = next_addr;
    }

    /* Fill any remaining scanlines below the last strip with background color */
    if (fill_rest_bg && y < height) {
        for (; y < height; y++) {
            for (uint32_t x = 0; x < width; x++)
                put_pixel_dirty(out_buf, width, x, y, fld_col, force_dirty, dirty);
        }
    }

    overlay_sw_cursor(dev, out_buf, width, height, force_dirty, dirty);

    dev->display_dirty = 0;
    dev->first_frame   = 0;
    return 0;
}
