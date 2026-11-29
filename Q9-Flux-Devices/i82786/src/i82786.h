//-------------------------------------------------------------------------------------------------
// File:        i82786.h
//
// Description: Target-agnostic emulation of the Intel A82786 CHMOS Graphics Coprocessor
//              (BIU, Graphics Processor command queue, Display Processor strip/tile compositor,
//              IMS G170/G176 CLUT, and linear slave VRAM window). No host malloc is used;
//              VRAM and scanout buffers are provided statically by the caller.
// Owner:       afoe / ida
// Version:     0.30
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Stage 1: BIU, 128-B internal registers, DP LD/DMP, IRQ, CLUT, VRAM       | ida
// 26-11-27| 0.20| Stage 2: DP strip/tile compositor, min/max dirty rect, hardware cursor   | ida
// 26-11-27| 0.30| Stage 3: GP command queue and core drawing/blit ops; Q9 header format    | ida
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9_I82786_H
#define Q9_I82786_H

#include <stdint.h>
#include "i82786_regs.h"

//-------------------------------------------------------------------------------------------------
// Dirty bounding box (min/max X and Y) for remote viewer transmission
//-------------------------------------------------------------------------------------------------
typedef struct {
    int min_x;
    int min_y;
    int max_x;
    int max_y;
    int valid;              /* 1 = at least one pixel changed, 0 = unchanged                    */
} i82786_dirty_rect_t;

//-------------------------------------------------------------------------------------------------
// Hardware cursor state (for separate cursor telegrams to the Q9-Frame client)
//-------------------------------------------------------------------------------------------------
typedef struct {
    int      enabled;       /* VStat.CsrOn                                                      */
    uint16_t mode;          /* DCB CsrMode (CsrStyle | CsrPad)                                  */
    uint16_t x;             /* DCB CsrXPos                                                      */
    uint16_t y;             /* DCB CsrYPos                                                      */
    uint16_t pattern[16];   /* DCB CsrPat0..15                                                  */
    uint32_t pos_gen;       /* Incremented on position or enable change                         */
    uint32_t shape_gen;     /* Incremented on pattern or mode change                            */
} i82786_cursor_t;

//-------------------------------------------------------------------------------------------------
// Graphics Processor (GP) drawing context registers
//-------------------------------------------------------------------------------------------------
typedef struct {
    uint32_t bm_base;       /* Active bitmap origin address in VRAM (even byte)                 */
    uint16_t bm_xmax;       /* Active bitmap xmax (width - 1)                                   */
    uint16_t bm_ymax;       /* Active bitmap ymax (height - 1)                                  */
    uint8_t  bm_bpp;        /* Active bitmap bits per pixel (1, 2, 4, or 8)                     */
    uint32_t bm_stride;     /* Active bitmap row stride in bytes (even)                         */

    int32_t  clip_xmin;     /* Clipping rectangle (inclusive)                                   */
    int32_t  clip_ymin;
    int32_t  clip_xmax;
    int32_t  clip_ymax;

    uint16_t fg_color;      /* Foreground color word (pixel value replicated)                   */
    uint16_t bg_color;      /* Background color word (pixel value replicated)                   */
    uint16_t color_mask;    /* Color bit mask (1 = update bit, 0 = preserve)                    */
    uint8_t  log_op;        /* Raster operation FCode (0..15)                                   */

    uint16_t texture;       /* 16-bit line/rect texture pattern                                 */
    uint8_t  tex_transp;    /* 0 = opaque texture, 1 = transparent texture                      */
    uint8_t  tex_bit;       /* Current bit index (0..15) in texture pattern                     */

    uint32_t charset_base;  /* Character set descriptor base address                            */
    uint8_t  charset_word;  /* 0 = byte character codes, 1 = word character codes               */
    uint16_t char_orient;   /* Character path and rotation                                      */
    int16_t  char_space;    /* Inter-character spacing                                          */

    int32_t  gcpp_x;        /* Graphics Current Position Pointer X                              */
    int32_t  gcpp_y;        /* Graphics Current Position Pointer Y                              */
    uint8_t  pick_mode;     /* 1 = PICK mode active (no VRAM writes)                            */
} i82786_gp_ctx_t;

//-------------------------------------------------------------------------------------------------
// Board address map configuration
//-------------------------------------------------------------------------------------------------
typedef struct {
    uint32_t io_offset;     /* Offset of 128-byte 82786 register block (default 0x0000)         */
    uint32_t clut_offset;   /* Offset of CLUT window (default 0x0080)                           */
    uint32_t epci_offset;   /* Offset of SC2661 EPCI UART window (default 0x00C0)               */
    uint32_t vram_offset;   /* Offset of CPU VRAM slave window (default 0x0100)                 */
    uint8_t  clut_8bit;     /* 0 = 6-bit DAC (IMS G170), 1 = 8-bit DAC                          */
    uint8_t  clut_stride;   /* Byte stride of the 4 CLUT registers (1 or 2, default 2)          */
    uint8_t  sw_cursor;     /* 0 = cursor via telegrams, 1 = fallback draw into scanout         */
} i82786_config_t;

//-------------------------------------------------------------------------------------------------
// Main Intel A82786 device state
//-------------------------------------------------------------------------------------------------
typedef struct {
    i82786_config_t cfg;

    /* Externally provided graphics DRAM (no malloc) */
    uint8_t  *vram;
    uint32_t  vram_size;    /* Size in bytes (<= 4 MB)                                          */

    /* BIU Internal Registers (0x00 .. 0x0E) */
    uint16_t  biu_reloc;
    uint16_t  biu_ctrl;     /* VR, WT, BCP, GI(RO), DI(RO), WP1, WP2                            */
    uint16_t  biu_refresh;
    uint16_t  biu_dram_ctrl;
    uint16_t  biu_disp_prio;
    uint16_t  biu_gp_prio;
    uint16_t  biu_ext_prio;

    /* GP Internal Registers (0x20 .. 0x2A), Control Registers, and Context */
    uint16_t  gp_opcode;    /* GR0                                                              */
    uint16_t  gp_param1;    /* GR1                                                              */
    uint16_t  gp_param2;    /* GR2                                                              */
    uint16_t  gp_status;    /* GSTAT                                                            */
    uint32_t  gp_ip;        /* 22-bit GCIP (even byte address)                                  */
    uint16_t  gp_poem;      /* Poll Mask (ID 0x0003)                                            */
    uint16_t  gp_imr;       /* Interrupt Mask (ID 0x0004, 0 = enabled)                          */
    uint32_t  gp_sp;        /* 22-bit Stack Pointer (ID 0x010C, CALL/RETURN)                    */
    uint16_t  gp_cnt;       /* Character Count (ID 0x0015)                                      */
    int       gp_irq_latched;/* 1 = unmasked GP status event pending until GSTAT is read        */
    i82786_gp_ctx_t gp_ctx;

    /* DP Internal Registers (0x40 .. 0x4A) and 42-word Display Control Block */
    uint16_t  dp_opcode;
    uint16_t  dp_param1;
    uint16_t  dp_param2;
    uint16_t  dp_param3;
    uint16_t  dp_status;    /* DPStatus                                                         */
    uint16_t  dp_defvid;    /* Default Video                                                    */
    uint16_t  dcb[I82786_DCB_WORDS];
    int       dp_wp_armed;  /* 1 after first successful LD_ALL                                  */
    uint16_t  dp_frame_cnt; /* Frame interrupt counter (Frint)                                  */

    /* IMS G170/G176 CLUT (256 x RGB888) */
    uint8_t   clut_rgb[256][3];
    uint8_t   clut_waddr;
    uint8_t   clut_wcomp;   /* 0=R, 1=G, 2=B                                                    */
    uint8_t   clut_raddr;
    uint8_t   clut_rcomp;   /* 0=R, 1=G, 2=B                                                    */
    uint8_t   clut_mask;    /* Pixel read mask (default 0xFF)                                   */
    uint32_t  clut_gen;     /* Generation counter for videobridge                               */

    /* Cursor and scanout state */
    i82786_cursor_t cursor;
    int       display_dirty;/* 1 = scanout recomposition required on next frame                 */
    int       first_frame;  /* 1 = scanout buffer has never been rendered yet                   */

    /* On-board SC2661 EPCI UART at cfg.epci_offset (0x00C0) for serial mouse */
    uint8_t   epci_rx[128];
    uint8_t   epci_rx_head;
    uint8_t   epci_rx_tail;
    uint8_t   epci_rx_count;
    uint8_t   epci_cmd;     /* EPCI Command Register (Bit 2 = IRQIn, Bit 0 = IRQOut)            */
    uint8_t   epci_mode[2]; /* EPCI Mode Registers MR1/MR2                                      */
    uint8_t   epci_mode_idx;
    int       mouse_have_pos;
    int32_t   mouse_last_x;
    int32_t   mouse_last_y;
    uint8_t   mouse_last_btn;
} i82786_t;

//-------------------------------------------------------------------------------------------------
// Function:    i82786_default_config
// Description: Return the default VCS-HRG-82786 board address map configuration.
// Parameter:   void                                    no parameter
// Return:      i82786_config_t                         default configuration struct
//-------------------------------------------------------------------------------------------------
i82786_config_t i82786_default_config(void);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_init
// Description: Initialize an i82786 device instance with an external static VRAM buffer.
// Parameter:   i82786_t *dev                           device state to initialize
//              uint8_t *vram                           externally allocated VRAM buffer
//              uint32_t vram_size                      VRAM buffer size in bytes (<= 4 MB)
//              const i82786_config_t *cfg              optional config (NULL = default)
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int i82786_init(i82786_t *dev, uint8_t *vram, uint32_t vram_size, const i82786_config_t *cfg);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_reset
// Description: Reset the 82786 device into its hardware power-on reset state.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_reset(i82786_t *dev);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_read8 / i82786_write8 / i82786_read16 / i82786_write16 /
//              i82786_read32 / i82786_write32
// Description: Perform 8-, 16-, or 32-bit bus reads and writes at byte offset relative to board
//              base (dispatches to 128-B internal registers, CLUT window, or slave VRAM window).
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset relative to board base
//              uint8_t / uint16_t / uint32_t val       value to write (write functions only)
// Return:      uint8_t / uint16_t / uint32_t / void    value read (read functions) or void
//-------------------------------------------------------------------------------------------------
uint8_t  i82786_read8  (i82786_t *dev, uint32_t offset);
void     i82786_write8 (i82786_t *dev, uint32_t offset, uint8_t  val);
uint16_t i82786_read16 (i82786_t *dev, uint32_t offset);
void     i82786_write16(i82786_t *dev, uint32_t offset, uint16_t val);
uint32_t i82786_read32 (i82786_t *dev, uint32_t offset);
void     i82786_write32(i82786_t *dev, uint32_t offset, uint32_t val);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_gp_trigger
// Description: Trigger GP command execution when GR0 is written with GECL = 0.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_gp_trigger(i82786_t *dev);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_gp_step
// Description: Execute up to max_cmds commands from the VRAM GP command queue while GPOLL == 0.
// Parameter:   i82786_t *dev                           device state
//              uint32_t max_cmds                       maximum commands to execute (0 = until halt)
// Return:      uint32_t                                number of GP commands executed
//-------------------------------------------------------------------------------------------------
uint32_t i82786_gp_step(i82786_t *dev, uint32_t max_cmds);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_vsync_tick
// Description: Advance Display Processor VSYNC logic (Loop Mode re-execution and Frint divider).
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_vsync_tick(i82786_t *dev);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_irq_pending
// Description: Query whether the combined 82786 interrupt line (BIU.DI | BIU.GI) is asserted.
// Parameter:   const i82786_t *dev                     device state
// Return:      int                                     1 if IRQ is active, 0 otherwise
//-------------------------------------------------------------------------------------------------
int i82786_irq_pending(const i82786_t *dev);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_get_cursor
// Description: Copy the current hardware cursor state (position, pattern, generation counters).
// Parameter:   const i82786_t *dev                     device state
//              i82786_cursor_t *out                    destination cursor snapshot
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_get_cursor(const i82786_t *dev, i82786_cursor_t *out);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_get_display_size
// Description: Compute the active display width and height from DCB HFld/VFld registers.
// Parameter:   const i82786_t *dev                     device state
//              uint32_t *width                         output display width in pixels (may be NULL)
//              uint32_t *height                        output display height in pixels (may be NULL)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_get_display_size(const i82786_t *dev, uint32_t *width, uint32_t *height);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_dp_render
// Description: Compose the active DP strip/tile descriptor list from VRAM into an 8-bpp scanout
//              bitmap and return the tight min/max dirty bounding box.
// Parameter:   i82786_t *dev                           device state
//              uint8_t *out_buf                        caller-owned 8-bpp scanout buffer
//              uint32_t out_cap                        capacity of out_buf in bytes
//              i82786_dirty_rect_t *dirty              output dirty bounding box
// Return:      int                                     0 on success, -1 if buffer invalid/small
//-------------------------------------------------------------------------------------------------
int i82786_dp_render(i82786_t *dev, uint8_t *out_buf, uint32_t out_cap,
                     i82786_dirty_rect_t *dirty);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_update_irq_bits
// Description: Internal helper shared between i82786.c and i82786_gp.c to refresh BIU.DI/BIU.GI.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_update_irq_bits(i82786_t *dev);

//-------------------------------------------------------------------------------------------------
// Function:    i82786_inject_mouse
// Description: Inject an absolute host mouse position and button mask (1=L, 2=M, 4=R) by
//              encoding the delta as a 5-byte Mouse Systems (Genius) packet into the on-board
//              SC2661 EPCI receive FIFO.
// Parameter:   i82786_t *dev                           device state
//              uint16_t x                              screen X coordinate
//              uint16_t y                              screen Y coordinate
//              uint8_t buttons                         button bitmask (1=left, 2=middle, 4=right)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_inject_mouse(i82786_t *dev, uint16_t x, uint16_t y, uint8_t buttons);

#endif /* Q9_I82786_H */
