//-------------------------------------------------------------------------------------------------
// File:        i82786.c
//
// Description: Core implementation of the Intel A82786 CHMOS Graphics Coprocessor: BIU internal
//              registers (Relocation, Control, WP1/WP2, Refresh, Priorities), GP/DP internal
//              registers, 42-word Display Control Block (LD_Reg/LD_All/Dmp_Reg/Dmp_All incl.
//              Loop Mode, Write Protect, ECL, and RCD), IRQ arbitration, IMS G170/G176 CLUT,
//              and linear slave VRAM window.
// Owner:       afoe / ida
// Version:     0.31
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Stage 1: BIU, 128-B internal registers, DP LD/DMP, IRQ, CLUT, VRAM       | ida
// 26-11-27| 0.20| Stage 2: first_frame tracking for DP compositor                          | ida
// 26-11-27| 0.30| Stage 3: GP trigger integration and Q9-Forge header alignment            | ida
// 26-11-27| 0.31| Complete function headers (Parameter/Return) and English code comments   | ida
//---------+-----+--------------------------------------------------------------------------+------

#include "i82786.h"
#include <string.h>

//-------------------------------------------------------------------------------------------------
// Function:    vram_read16_be
// Description: Read a 16-bit word from graphics VRAM at an even 22-bit byte address using
//              1:1 68000/82786 big-endian word layout.
// Parameter:   const i82786_t *dev                     device state
//              uint32_t addr                           22-bit VRAM byte address
// Return:      uint16_t                                16-bit word value (0 if out of range)
//-------------------------------------------------------------------------------------------------
static uint16_t vram_read16_be(const i82786_t *dev, uint32_t addr)
{
    addr &= 0x3FFFFEu; /* 22-bit even byte address */
    if (addr + 1u >= dev->vram_size)
        return 0;
    return (uint16_t)(((uint16_t)dev->vram[addr] << 8) | dev->vram[addr + 1u]);
}

//-------------------------------------------------------------------------------------------------
// Function:    vram_write16_be
// Description: Write a 16-bit word to graphics VRAM at an even 22-bit byte address and mark
//              the display dirty for the next scanout frame.
// Parameter:   i82786_t *dev                           device state
//              uint32_t addr                           22-bit VRAM byte address
//              uint16_t val                            16-bit word value to store
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void vram_write16_be(i82786_t *dev, uint32_t addr, uint16_t val)
{
    addr &= 0x3FFFFEu;
    if (addr + 1u >= dev->vram_size)
        return;
    dev->vram[addr]      = (uint8_t)(val >> 8);
    dev->vram[addr + 1u] = (uint8_t)(val & 0xFFu);
    dev->display_dirty   = 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_update_irq_bits
// Description: Recompute the read-only BIU Control interrupt bits (DI and GI) from DPStatus /
//              IntMsk and GSTAT / GIMR according to the 1988 Intel User's Manual.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_update_irq_bits(i82786_t *dev)
{
    /* Mask bit 5 (reserved) in DPStatus; GP IRQ uses latched event state (incl. GPOLL bit 7) */
    uint8_t dp_active = (uint8_t)((dev->dp_status & ~dev->dcb[I82786_DCB_INTMSK]) & 0xDFu);

    if (dp_active != 0u)
        dev->biu_ctrl |= I82786_BIU_DI;
    else
        dev->biu_ctrl &= (uint16_t)~I82786_BIU_DI;

    if (dev->gp_irq_latched)
        dev->biu_ctrl |= I82786_BIU_GI;
    else
        dev->biu_ctrl &= (uint16_t)~I82786_BIU_GI;
}

//-------------------------------------------------------------------------------------------------
// Function:    sync_cursor_from_dcb
// Description: Synchronize the exported hardware cursor state from the 42-word Display Control
//              Block. Increments pos_gen / shape_gen separately so remote clients can update
//              the cursor via compact telegrams without dirtying the scanout bitmap.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void sync_cursor_from_dcb(i82786_t *dev)
{
    int      new_en    = (dev->dcb[I82786_DCB_VSTAT] & I82786_VSTAT_CSRON) ? 1 : 0;
    uint16_t new_mode  = dev->dcb[I82786_DCB_CSR_MODE];
    int      hs        = (dev->dcb[I82786_DCB_CRTMODE] & 0x0001u) ? 1 : 0;
    int32_t  raw_x     = ((int32_t)dev->dcb[I82786_DCB_CSR_X] -
                          (int32_t)dev->dcb[I82786_DCB_HFLD_STRT]) << hs;
    int32_t  raw_y     = (int32_t)dev->dcb[I82786_DCB_CSR_Y] -
                         (int32_t)dev->dcb[I82786_DCB_VFLD_STRT];
    uint16_t new_x     = (raw_x > 0) ? (uint16_t)raw_x : 0u;
    uint16_t new_y     = (raw_y > 0) ? (uint16_t)raw_y : 0u;
    int      shape_chg = (new_mode != dev->cursor.mode);
    int      pos_chg   = (new_en != dev->cursor.enabled ||
                          new_x  != dev->cursor.x       ||
                          new_y  != dev->cursor.y);

    /* Compare all 16 rows of the hardware cursor pattern */
    for (unsigned i = 0; i < 16u; i++) {
        uint16_t pat = dev->dcb[I82786_DCB_CSR_PAT0 + i];
        if (pat != dev->cursor.pattern[i]) {
            dev->cursor.pattern[i] = pat;
            shape_chg = 1;
        }
    }

    dev->cursor.enabled = new_en;
    dev->cursor.mode    = new_mode;
    dev->cursor.x       = new_x;
    dev->cursor.y       = new_y;

    /* Only mark display_dirty when software-cursor fallback is enabled */
    if (shape_chg) {
        dev->cursor.shape_gen++;
        if (dev->cfg.sw_cursor)
            dev->display_dirty = 1;
    }
    if (pos_chg) {
        dev->cursor.pos_gen++;
        if (dev->cfg.sw_cursor)
            dev->display_dirty = 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    is_crt_timing_reg
// Description: Check whether a DCB word index belongs to the CRT timing registers (0x06..0x0D)
//              protected by the DP Opcode Write-Protect (WP) bit.
// Parameter:   uint16_t idx                            DCB register index (0..41)
// Return:      int                                     1 if CRT timing register, 0 otherwise
//-------------------------------------------------------------------------------------------------
static int is_crt_timing_reg(uint16_t idx)
{
    return (idx >= I82786_DCB_HSYNC_STP && idx <= I82786_DCB_FRAME_LEN);
}

//-------------------------------------------------------------------------------------------------
// Function:    dcb_write_word
// Description: Write a single word into the 42-word Display Control Block while enforcing CRT
//              Write-Protect (WP), resetting the Frint counter on Frint updates, and flagging
//              display_dirty for visible display parameter changes.
// Parameter:   i82786_t *dev                           device state
//              uint16_t idx                            DCB register index (0..41)
//              uint16_t val                            16-bit value to write
//              int honor_wp                            1 to enforce WP protection, 0 to bypass
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void dcb_write_word(i82786_t *dev, uint16_t idx, uint16_t val, int honor_wp)
{
    if (idx >= I82786_DCB_WORDS)
        return;

    /* WP protects CRT timing registers only after the first successful LD_ALL */
    if (honor_wp && dev->dp_wp_armed && (dev->dp_opcode & I82786_DP_WP) &&
        is_crt_timing_reg(idx))
        return;

    if (dev->dcb[idx] != val) {
        dev->dcb[idx] = val;
        if (idx == I82786_DCB_FRINT)
            dev->dp_frame_cnt = 0;

        /* Cursor registers are tracked separately by sync_cursor_from_dcb() */
        if (idx != I82786_DCB_INTMSK && idx != I82786_DCB_FRINT &&
            idx < I82786_DCB_CSR_MODE)
            dev->display_dirty = 1;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    dp_execute_command
// Description: Execute the current Display Processor command (LD_Reg, LD_All, Dmp_Reg, Dmp_All)
//              from dp_opcode and dp_param1..3. Handles Loop Mode (LP), Write Protect (WP),
//              ECL completion flags, and Reserved Command (RCD) errors.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void dp_execute_command(i82786_t *dev)
{
    uint8_t  op   = (uint8_t)(dev->dp_opcode >> 8);
    int      loop = (dev->dp_opcode & I82786_DP_LP) ? 1 : 0;
    uint32_t addr = ((uint32_t)(dev->dp_param2 & 0x003Fu) << 16) |
                    (uint32_t)(dev->dp_param1 & 0xFFFEu);

    switch (op) {
    case I82786_DP_OP_LD_REG: {
        uint16_t reg_idx = dev->dp_param1 & 0x003Fu;
        dcb_write_word(dev, reg_idx, dev->dp_param2, 1);
        sync_cursor_from_dcb(dev);
        break;
    }
    case I82786_DP_OP_LD_ALL: {
        for (uint16_t i = 0; i < I82786_DCB_WORDS; i++) {
            uint16_t w = vram_read16_be(dev, addr + (uint32_t)i * 2u);
            dcb_write_word(dev, i, w, 1);
        }
        dev->dp_wp_armed = 1; /* Arm CRT timing write-protect after first LD_ALL */
        sync_cursor_from_dcb(dev);
        break;
    }
    case I82786_DP_OP_DMP_REG: {
        uint16_t reg_idx = dev->dp_param1 & 0x003Fu;
        dev->dp_param2   = (reg_idx < I82786_DCB_WORDS) ? dev->dcb[reg_idx] : 0u;
        break;
    }
    case I82786_DP_OP_DMP_ALL: {
        for (uint16_t i = 0; i < I82786_DCB_WORDS; i++)
            vram_write16_be(dev, addr + (uint32_t)i * 2u, dev->dcb[i]);
        break;
    }
    default:
        /* Unknown DP opcode: set RCD, exit Loop Mode, and assert ECL */
        dev->dp_status |= I82786_DPSTAT_RCD | I82786_DPSTAT_ECL;
        dev->dp_opcode  = (uint16_t)((dev->dp_opcode & ~I82786_DP_LP) | I82786_DP_ECL);
        i82786_update_irq_bits(dev);
        return;
    }

    /* In Loop Mode, ECL remains 0 so the command re-executes on every VSYNC */
    if (!loop) {
        dev->dp_opcode |= I82786_DP_ECL;
        dev->dp_status |= I82786_DPSTAT_ECL;
    }
    i82786_update_irq_bits(dev);
}

//-------------------------------------------------------------------------------------------------
// Function:    reg_read16
// Description: Read a 16-bit register from the 128-byte Internal Register Block (BIU/GP/DP).
//              Reading DPStatus clears unmasked active status bits and ECL as required by the
//              Intel 82786 specification.
// Parameter:   i82786_t *dev                           device state
//              uint32_t reg_off                        even byte offset (0x00..0x7E)
// Return:      uint16_t                                16-bit register value (0 for reserved)
//-------------------------------------------------------------------------------------------------
static uint16_t reg_read16(i82786_t *dev, uint32_t reg_off)
{
    switch (reg_off & 0x7Eu) {
    /* Bus Interface Unit (0x00..0x0E) */
    case I82786_REG_RELOC:     return dev->biu_reloc;
    case I82786_REG_BIU_CTRL:  i82786_update_irq_bits(dev); return dev->biu_ctrl;
    case I82786_REG_REFRESH:   return dev->biu_refresh;
    case I82786_REG_DRAM_CTRL: return dev->biu_dram_ctrl;
    case I82786_REG_DISP_PRIO: return dev->biu_disp_prio;
    case I82786_REG_GP_PRIO:   return dev->biu_gp_prio;
    case I82786_REG_EXT_PRIO:  return dev->biu_ext_prio;

    /* Graphics Processor (0x20..0x2A) */
    case I82786_REG_GP_OPCODE: return dev->gp_opcode;
    case I82786_REG_GP_PARAM1: return dev->gp_param1;
    case I82786_REG_GP_PARAM2: return dev->gp_param2;
    case I82786_REG_GP_STATUS: {
        uint16_t val    = dev->gp_status;
        uint8_t  unmask = (uint8_t)(~dev->gp_imr & 0x7Fu);
        /* Clear active exception bits (0..6) and de-assert BIU.GI; preserve GPOLL (bit 7) */
        dev->gp_status     &= (uint16_t)~unmask;
        dev->gp_irq_latched = 0;
        i82786_update_irq_bits(dev);
        return val;
    }
    case I82786_REG_GP_IPL:    return (uint16_t)(dev->gp_ip & 0xFFFFu);
    case I82786_REG_GP_IPH:    return (uint16_t)((dev->gp_ip >> 16) & 0x003Fu);

    /* Display Processor (0x40..0x4A) */
    case I82786_REG_DP_OPCODE: return dev->dp_opcode;
    case I82786_REG_DP_PARAM1: return dev->dp_param1;
    case I82786_REG_DP_PARAM2: return dev->dp_param2;
    case I82786_REG_DP_PARAM3: return dev->dp_param3;
    case I82786_REG_DP_STATUS: {
        uint16_t val    = dev->dp_status;
        uint8_t  unmask = (uint8_t)(~dev->dcb[I82786_DCB_INTMSK] & 0xFFu);
        dev->dp_status &= (uint16_t)~(unmask | I82786_DPSTAT_ECL);
        i82786_update_irq_bits(dev);
        return val;
    }
    case I82786_REG_DP_DEFVID: return dev->dp_defvid;

    default:
        return 0; /* Reserved locations read as 0 */
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    reg_write16
// Description: Write a 16-bit register in the 128-byte Internal Register Block (BIU/GP/DP).
//              Enforces BIU WP1/WP2 write protection and triggers GP or DP command execution
//              when GECL or ECL is written as 0.
// Parameter:   i82786_t *dev                           device state
//              uint32_t reg_off                        even byte offset (0x00..0x7E)
//              uint16_t val                            16-bit value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void reg_write16(i82786_t *dev, uint32_t reg_off, uint16_t val)
{
    uint32_t r = reg_off & 0x7Eu;

    /* Enforce BIU write protection (Manual Section 4.2.2) */
    if (r <= I82786_REG_EXT_PRIO) {
        if (dev->biu_ctrl & I82786_BIU_WP2)
            return; /* Permanent lock until hardware reset */
        if ((dev->biu_ctrl & I82786_BIU_WP1) && r != I82786_REG_BIU_CTRL)
            return; /* All other BIU registers locked */
    }

    switch (r) {
    /* Bus Interface Unit (0x00..0x0E) */
    case I82786_REG_RELOC:
        dev->biu_reloc = val;
        break;
    case I82786_REG_BIU_CTRL: {
        uint16_t ro_bits = dev->biu_ctrl & (I82786_BIU_DI | I82786_BIU_GI);
        if (dev->biu_ctrl & I82786_BIU_WP1) {
            /* Only WP1 and WP2 remain writable while WP1 is set */
            uint16_t keep = dev->biu_ctrl & (uint16_t)~(I82786_BIU_WP1 | I82786_BIU_WP2);
            dev->biu_ctrl = keep | (val & (I82786_BIU_WP1 | I82786_BIU_WP2));
        } else {
            uint16_t rw_mask = (uint16_t)(0x007Fu & ~(I82786_BIU_DI | I82786_BIU_GI));
            dev->biu_ctrl    = ro_bits | (val & rw_mask);
        }
        break;
    }
    case I82786_REG_REFRESH:   dev->biu_refresh   = val & 0x003Fu; break;
    case I82786_REG_DRAM_CTRL: dev->biu_dram_ctrl = val & 0x007Fu; break;
    case I82786_REG_DISP_PRIO: dev->biu_disp_prio = val & 0x003Fu; break;
    case I82786_REG_GP_PRIO:   dev->biu_gp_prio   = val & 0x003Fu; break;
    case I82786_REG_EXT_PRIO:  dev->biu_ext_prio  = val & 0x0038u; break;

    /* Graphics Processor (0x20..0x2A) */
    case I82786_REG_GP_OPCODE:
        dev->gp_opcode = val;
        if (!(val & I82786_GP_GECL))
            i82786_gp_trigger(dev);
        break;
    case I82786_REG_GP_PARAM1:
        dev->gp_param1 = val;
        break;
    case I82786_REG_GP_PARAM2:
        dev->gp_param2 = val & 0x003Fu;
        break;
    case I82786_REG_GP_STATUS:
        dev->gp_status = val & 0x00FFu;
        i82786_update_irq_bits(dev);
        break;
    case I82786_REG_GP_IPL:
        dev->gp_ip = (dev->gp_ip & 0x003F0000u) | (uint32_t)(val & 0xFFFEu);
        break;
    case I82786_REG_GP_IPH:
        dev->gp_ip = (dev->gp_ip & 0x0000FFFFu) | ((uint32_t)(val & 0x003Fu) << 16);
        break;

    /* Display Processor (0x40..0x4A) */
    case I82786_REG_DP_OPCODE: {
        int was_loop   = (dev->dp_opcode & I82786_DP_LP) ? 1 : 0;
        dev->dp_opcode = val;
        if (was_loop && !(val & I82786_DP_LP)) {
            /* Exiting Loop Mode asserts ECL */
            dev->dp_opcode |= I82786_DP_ECL;
            dev->dp_status |= I82786_DPSTAT_ECL;
            i82786_update_irq_bits(dev);
        } else if (!(val & I82786_DP_ECL)) {
            dp_execute_command(dev);
        }
        break;
    }
    case I82786_REG_DP_PARAM1: dev->dp_param1 = val;           break;
    case I82786_REG_DP_PARAM2: dev->dp_param2 = val;           break;
    case I82786_REG_DP_PARAM3: dev->dp_param3 = val;           break;
    case I82786_REG_DP_STATUS: break; /* Read-only */
    case I82786_REG_DP_DEFVID: dev->dp_defvid = val & 0x00FFu; break;

    default:
        break; /* Reserved locations ignore writes */
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    clut_scale_in / clut_scale_out
// Description: Convert between 6-bit (IMS G170) or 8-bit DAC values and internal 8-bit RGB.
// Parameter:   const i82786_t *dev                     device state
//              uint8_t val                             DAC or 8-bit component value
// Return:      uint8_t                                 scaled component value
//-------------------------------------------------------------------------------------------------
static uint8_t clut_scale_in(const i82786_t *dev, uint8_t val)
{
    if (dev->cfg.clut_8bit)
        return val;
    uint8_t v6 = (uint8_t)(val & 0x3Fu);
    return (uint8_t)((v6 << 2) | (v6 >> 4));
}

static uint8_t clut_scale_out(const i82786_t *dev, uint8_t val8)
{
    return dev->cfg.clut_8bit ? val8 : (uint8_t)(val8 >> 2);
}

//-------------------------------------------------------------------------------------------------
// Function:    clut_read8
// Description: Read one byte from the IMS G170/G176 CLUT register window (with RGB auto-inc).
// Parameter:   i82786_t *dev                           device state
//              uint32_t rel                            byte offset relative to cfg.clut_offset
// Return:      uint8_t                                 register or palette component value
//-------------------------------------------------------------------------------------------------
static uint8_t clut_read8(i82786_t *dev, uint32_t rel)
{
    uint32_t reg = (dev->cfg.clut_stride > 1u) ? (rel / dev->cfg.clut_stride) : rel;
    switch (reg & 3u) {
    case I82786_CLUT_REG_WADDR:
        return dev->clut_waddr;
    case I82786_CLUT_REG_DATA: {
        uint8_t v = clut_scale_out(dev, dev->clut_rgb[dev->clut_raddr][dev->clut_rcomp]);
        dev->clut_rcomp++;
        if (dev->clut_rcomp >= 3u) {
            dev->clut_rcomp = 0;
            dev->clut_raddr = (uint8_t)(dev->clut_raddr + 1u);
        }
        return v;
    }
    case I82786_CLUT_REG_MASK:
        return dev->clut_mask;
    case I82786_CLUT_REG_RADDR:
        return dev->clut_raddr;
    default:
        return 0;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    clut_write8
// Description: Write one byte to the IMS G170/G176 CLUT register window (with RGB auto-inc).
// Parameter:   i82786_t *dev                           device state
//              uint32_t rel                            byte offset relative to cfg.clut_offset
//              uint8_t val                             byte value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void clut_write8(i82786_t *dev, uint32_t rel, uint8_t val)
{
    uint32_t reg = (dev->cfg.clut_stride > 1u) ? (rel / dev->cfg.clut_stride) : rel;
    switch (reg & 3u) {
    case I82786_CLUT_REG_WADDR:
        dev->clut_waddr = val;
        dev->clut_wcomp = 0;
        break;
    case I82786_CLUT_REG_DATA:
        dev->clut_rgb[dev->clut_waddr][dev->clut_wcomp] = clut_scale_in(dev, val);
        dev->clut_wcomp++;
        if (dev->clut_wcomp >= 3u) {
            dev->clut_wcomp = 0;
            dev->clut_waddr = (uint8_t)(dev->clut_waddr + 1u);
            dev->clut_gen++;
        }
        break;
    case I82786_CLUT_REG_MASK:
        dev->clut_mask     = val;
        dev->display_dirty = 1;
        break;
    case I82786_CLUT_REG_RADDR:
        dev->clut_raddr = val;
        dev->clut_rcomp = 0;
        break;
    default:
        break;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_default_config
// Description: Return the default VCS-HRG-82786 board address map configuration.
// Parameter:   void                                    no parameter
// Return:      i82786_config_t                         default configuration struct
//-------------------------------------------------------------------------------------------------
i82786_config_t i82786_default_config(void)
{
    i82786_config_t cfg;
    cfg.io_offset   = I82786_DEFAULT_IO_OFF;
    cfg.clut_offset = I82786_DEFAULT_CLUT_OFF;
    cfg.epci_offset = I82786_DEFAULT_EPCI_OFF;
    cfg.vram_offset = I82786_DEFAULT_VRAM_OFF;
    cfg.clut_8bit   = 0; /* 6-bit IMS G170 DAC (matches g.a Clut Depth = 0) */
    cfg.clut_stride = 2; /* 68000 16-bit bus byte stride */
    cfg.sw_cursor   = 0; /* Separate hardware cursor telegrams by default */
    return cfg;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_init
// Description: Initialize an i82786 device instance with an external static VRAM buffer.
// Parameter:   i82786_t *dev                           device state to initialize
//              uint8_t *vram                           externally allocated VRAM buffer
//              uint32_t vram_size                      VRAM buffer size in bytes (<= 4 MB)
//              const i82786_config_t *cfg              optional config (NULL = default)
// Return:      int                                     0 on success, -1 on invalid parameters
//-------------------------------------------------------------------------------------------------
int i82786_init(i82786_t *dev, uint8_t *vram, uint32_t vram_size, const i82786_config_t *cfg)
{
    if (!dev || !vram || vram_size <= I82786_DEFAULT_VRAM_OFF ||
        vram_size > I82786_MAX_VRAM_SIZE)
        return -1;

    memset(dev, 0, sizeof(*dev));
    dev->cfg       = cfg ? *cfg : i82786_default_config();
    dev->vram      = vram;
    dev->vram_size = vram_size;
    memset(dev->vram, 0, vram_size);
    i82786_reset(dev);
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_reset
// Description: Reset all BIU, GP, DP, CLUT, and cursor registers to power-on reset state.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_reset(i82786_t *dev)
{
    if (!dev)
        return;

    /* BIU reset state: BCP=0 (8-bit reg access), WP1=0, WP2=0, GI=0, DI=0 */
    dev->biu_reloc     = 0;
    dev->biu_ctrl      = 0;
    dev->biu_refresh   = 0x003Fu;
    dev->biu_dram_ctrl = 0;
    dev->biu_disp_prio = 0;
    dev->biu_gp_prio   = 0;
    dev->biu_ext_prio  = 0;

    /* GP reset state: GPOLL=1, all interrupts masked, default ROP=Source */
    dev->gp_opcode     = I82786_GP_GECL;
    dev->gp_param1     = 0;
    dev->gp_param2     = 0;
    dev->gp_status     = I82786_GSTAT_GPOLL;
    dev->gp_ip         = 0;
    dev->gp_poem       = 0;
    dev->gp_imr        = 0x00FFu;
    dev->gp_sp          = 0;
    dev->gp_cnt         = 0;
    dev->gp_irq_latched = 0;
    memset(&dev->gp_ctx, 0, sizeof(dev->gp_ctx));
    dev->gp_ctx.color_mask = 0xFFFFu;
    dev->gp_ctx.log_op     = 0x05u; /* Source */
    dev->gp_ctx.texture    = 0xFFFFu;

    /* DP reset state: idle (ECL=1), all interrupts masked */
    dev->dp_opcode     = I82786_DP_ECL;
    dev->dp_param1     = 0;
    dev->dp_param2     = 0;
    dev->dp_param3     = 0;
    dev->dp_status     = 0;
    dev->dp_defvid     = 0;
    memset(dev->dcb, 0, sizeof(dev->dcb));
    dev->dcb[I82786_DCB_INTMSK] = 0x00FFu;
    dev->dp_wp_armed   = 0;
    dev->dp_frame_cnt  = 0;

    /* Initialize CLUT to linear grayscale ramp */
    for (unsigned i = 0; i < 256u; i++) {
        dev->clut_rgb[i][0] = (uint8_t)i;
        dev->clut_rgb[i][1] = (uint8_t)i;
        dev->clut_rgb[i][2] = (uint8_t)i;
    }
    dev->clut_waddr    = 0;
    dev->clut_wcomp    = 0;
    dev->clut_raddr    = 0;
    dev->clut_rcomp    = 0;
    dev->clut_mask     = 0xFFu;
    dev->clut_gen++;

    memset(&dev->cursor, 0, sizeof(dev->cursor));
    dev->display_dirty  = 1;
    dev->first_frame    = 1;
    dev->epci_rx_head   = 0;
    dev->epci_rx_tail   = 0;
    dev->epci_rx_count  = 0;
    dev->epci_cmd       = 0;
    dev->epci_mode[0]   = 0;
    dev->epci_mode[1]   = 0;
    dev->epci_mode_idx  = 0;
    dev->mouse_have_pos = 0;
    dev->mouse_last_x   = 0;
    dev->mouse_last_y   = 0;
    dev->mouse_last_btn = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    epci_read8 / epci_write8
// Description: Minimal SC2661 EPCI UART register interface at cfg.epci_offset (0x00C0):
//              +1 = Data, +3 = Status (TxRdy|RxRdy|TxEmp), +5 = Mode (MR1/MR2), +7 = Command.
// Parameter:   i82786_t *dev                           device state
//              uint32_t rel                            byte offset relative to cfg.epci_offset
//              uint8_t val                             value to write (epci_write8 only)
// Return:      uint8_t / void                          register value read or void
//-------------------------------------------------------------------------------------------------
static uint8_t epci_read8(i82786_t *dev, uint32_t rel)
{
    switch (rel & 7u) {
    case 1u: { /* DataReg */
        if (dev->epci_rx_count == 0u)
            return 0u;
        uint8_t b = dev->epci_rx[dev->epci_rx_tail];
        dev->epci_rx_tail = (uint8_t)((dev->epci_rx_tail + 1u) & 127u);
        dev->epci_rx_count--;
        return b;
    }
    case 3u: { /* Status: Bit 0=TxRdy (only when TxEN=1), Bit 1=RxRdy, Bit 2=TxEmp */
        uint8_t st = 0x04u; /* TxEmp */
        if (dev->epci_cmd & 0x01u)
            st |= 0x01u; /* TxRdy */
        if (dev->epci_rx_count > 0u)
            st |= 0x02u; /* RxRdy */
        return st;
    }
    case 5u: /* ModReg */
        return dev->epci_mode[dev->epci_mode_idx & 1u];
    case 7u: /* CmdReg (reading resets mode register sequencer) */
        dev->epci_mode_idx = 0;
        return dev->epci_cmd;
    default:
        return 0u;
    }
}

static void epci_write8(i82786_t *dev, uint32_t rel, uint8_t val)
{
    switch (rel & 7u) {
    case 1u: /* DataReg TX (discard) */
        break;
    case 5u: /* ModReg (MR1 then MR2) */
        dev->epci_mode[dev->epci_mode_idx & 1u] = val;
        dev->epci_mode_idx ^= 1u;
        break;
    case 7u: /* CmdReg */
        dev->epci_cmd = val;
        break;
    default:
        break;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    epci_push_rx
// Description: Push one received serial byte into the SC2661 EPCI receive FIFO.
// Parameter:   i82786_t *dev                           device state
//              uint8_t byte                            serial byte to enqueue
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
static void epci_push_rx(i82786_t *dev, uint8_t byte)
{
    if (dev->epci_rx_count >= 128u)
        return;
    dev->epci_rx[dev->epci_rx_head] = byte;
    dev->epci_rx_head = (uint8_t)((dev->epci_rx_head + 1u) & 127u);
    dev->epci_rx_count++;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_inject_mouse
// Description: Encode an absolute host mouse update (x, y, buttons) as a 5-byte Mouse Systems
//              (Genius) serial packet into the on-board SC2661 EPCI FIFO.
// Parameter:   i82786_t *dev                           device state
//              uint16_t x                              screen X coordinate
//              uint16_t y                              screen Y coordinate
//              uint8_t buttons                         button bitmask (1=left, 2=middle, 4=right)
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_inject_mouse(i82786_t *dev, uint16_t x, uint16_t y, uint8_t buttons)
{
    if (!dev)
        return;

    /* Sync initial reference to the 82786 hardware cursor so host and guest align 1:1 */
    if (!dev->mouse_have_pos) {
        dev->mouse_last_x   = (int32_t)dev->cursor.x;
        dev->mouse_last_y   = (int32_t)dev->cursor.y;
        dev->mouse_have_pos = 1;
    }

    int32_t dx = (int32_t)x - dev->mouse_last_x;
    int32_t dy = (int32_t)y - dev->mouse_last_y;
    if (dx == 0 && dy == 0 && buttons == dev->mouse_last_btn)
        return;

    /* Clamp total movement to [-254..254] per 5-byte packet (split across dx1/dx2, dy1/dy2) */
    if (dx > 254)  dx = 254;
    if (dx < -254) dx = -254;
    if (dy > 254)  dy = 254;
    if (dy < -254) dy = -254;

    int8_t dx1 = (int8_t)(dx / 2);
    int8_t dx2 = (int8_t)(dx - dx1);
    /* ms_genius subtracts (dy1 + dy2) from mouse_y -> negate dy */
    int32_t ndy = -dy;
    int8_t dy1 = (int8_t)(ndy / 2);
    int8_t dy2 = (int8_t)(ndy - dy1);

    /* Mouse Systems sync byte: 0x80 | active-low bits (bit2=L, bit1=M, bit0=R) */
    uint8_t msc_btn = 0x07u;
    if (buttons & 1u) msc_btn &= (uint8_t)~0x04u; /* Left   */
    if (buttons & 2u) msc_btn &= (uint8_t)~0x02u; /* Middle */
    if (buttons & 4u) msc_btn &= (uint8_t)~0x01u; /* Right  */

    if (dev->epci_rx_count <= 123u) {
        epci_push_rx(dev, (uint8_t)(0x80u | msc_btn));
        epci_push_rx(dev, (uint8_t)dx1);
        epci_push_rx(dev, (uint8_t)dy1);
        epci_push_rx(dev, (uint8_t)dx2);
        epci_push_rx(dev, (uint8_t)dy2);
        dev->mouse_last_x  += dx;
        dev->mouse_last_y  += dy;
        dev->mouse_last_btn = buttons;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_read8
// Description: Read a single byte at offset relative to board base (registers, CLUT, or VRAM).
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
// Return:      uint8_t                                 byte value read
//-------------------------------------------------------------------------------------------------
uint8_t i82786_read8(i82786_t *dev, uint32_t offset)
{
    if (!dev)
        return 0;

    /* 128-byte 82786 Internal Register Block (68000 big-endian byte lanes) */
    if (offset >= dev->cfg.io_offset &&
        offset < dev->cfg.io_offset + I82786_REG_BLOCK_SIZE) {
        uint32_t r = offset - dev->cfg.io_offset;
        uint16_t w = reg_read16(dev, r & ~1u);
        return (r & 1u) ? (uint8_t)(w & 0xFFu) : (uint8_t)(w >> 8);
    }

    /* 64-byte CLUT window */
    if (offset >= dev->cfg.clut_offset && offset < dev->cfg.clut_offset + 0x40u)
        return clut_read8(dev, offset - dev->cfg.clut_offset);

    /* 64-byte SC2661 EPCI window */
    if (offset >= dev->cfg.epci_offset && offset < dev->cfg.epci_offset + 0x40u)
        return epci_read8(dev, offset - dev->cfg.epci_offset);

    /* Linear slave VRAM window */
    if (offset >= dev->cfg.vram_offset && offset < dev->vram_size)
        return dev->vram[offset];

    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_write8
// Description: Write a single byte at offset relative to board base (registers, CLUT, or VRAM).
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
//              uint8_t val                             byte value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_write8(i82786_t *dev, uint32_t offset, uint8_t val)
{
    if (!dev)
        return;

    if (offset >= dev->cfg.io_offset &&
        offset < dev->cfg.io_offset + I82786_REG_BLOCK_SIZE) {
        uint32_t r    = offset - dev->cfg.io_offset;
        uint32_t even = r & ~1u;
        uint16_t cur  = reg_read16(dev, even);
        uint16_t nw   = (r & 1u) ? (uint16_t)((cur & 0xFF00u) | val)
                                 : (uint16_t)((cur & 0x00FFu) | ((uint16_t)val << 8));
        reg_write16(dev, even, nw);
        return;
    }

    if (offset >= dev->cfg.clut_offset && offset < dev->cfg.clut_offset + 0x40u) {
        clut_write8(dev, offset - dev->cfg.clut_offset, val);
        return;
    }

    if (offset >= dev->cfg.epci_offset && offset < dev->cfg.epci_offset + 0x40u) {
        epci_write8(dev, offset - dev->cfg.epci_offset, val);
        return;
    }

    if (offset >= dev->cfg.vram_offset && offset < dev->vram_size) {
        if (dev->vram[offset] != val) {
            dev->vram[offset]  = val;
            dev->display_dirty = 1;
        }
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_read16
// Description: Read a 16-bit word at offset relative to board base (native 16-bit bus access).
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
// Return:      uint16_t                                16-bit word value read
//-------------------------------------------------------------------------------------------------
uint16_t i82786_read16(i82786_t *dev, uint32_t offset)
{
    if (!dev)
        return 0;

    if (offset >= dev->cfg.io_offset &&
        offset + 1u < dev->cfg.io_offset + I82786_REG_BLOCK_SIZE)
        return reg_read16(dev, offset - dev->cfg.io_offset);

    if (offset >= dev->cfg.vram_offset && offset + 1u < dev->vram_size)
        return (uint16_t)(((uint16_t)dev->vram[offset] << 8) | dev->vram[offset + 1u]);

    return (uint16_t)(((uint16_t)i82786_read8(dev, offset) << 8) |
                      i82786_read8(dev, offset + 1u));
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_write16
// Description: Write a 16-bit word at offset relative to board base (native 16-bit bus access).
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
//              uint16_t val                            16-bit word value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_write16(i82786_t *dev, uint32_t offset, uint16_t val)
{
    if (!dev)
        return;

    if (offset >= dev->cfg.io_offset &&
        offset + 1u < dev->cfg.io_offset + I82786_REG_BLOCK_SIZE) {
        reg_write16(dev, offset - dev->cfg.io_offset, val);
        return;
    }

    if (offset >= dev->cfg.vram_offset && offset + 1u < dev->vram_size) {
        uint8_t hi = (uint8_t)(val >> 8);
        uint8_t lo = (uint8_t)(val & 0xFFu);
        if (dev->vram[offset] != hi || dev->vram[offset + 1u] != lo) {
            dev->vram[offset]      = hi;
            dev->vram[offset + 1u] = lo;
            dev->display_dirty     = 1;
        }
        return;
    }

    i82786_write8(dev, offset,      (uint8_t)(val >> 8));
    i82786_write8(dev, offset + 1u, (uint8_t)(val & 0xFFu));
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_read32
// Description: Read a 32-bit big-endian longword as two consecutive 16-bit bus accesses.
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
// Return:      uint32_t                                32-bit value read
//-------------------------------------------------------------------------------------------------
uint32_t i82786_read32(i82786_t *dev, uint32_t offset)
{
    return ((uint32_t)i82786_read16(dev, offset) << 16) |
           (uint32_t)i82786_read16(dev, offset + 2u);
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_write32
// Description: Write a 32-bit big-endian longword as two consecutive 16-bit bus accesses.
// Parameter:   i82786_t *dev                           device state
//              uint32_t offset                         byte offset from board base
//              uint32_t val                            32-bit value to write
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_write32(i82786_t *dev, uint32_t offset, uint32_t val)
{
    i82786_write16(dev, offset,      (uint16_t)(val >> 16));
    i82786_write16(dev, offset + 2u, (uint16_t)(val & 0xFFFFu));
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_vsync_tick
// Description: Advance Display Processor VSYNC logic: re-executes active Loop Mode commands
//              and updates the Frint frame-interrupt divider.
// Parameter:   i82786_t *dev                           device state
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_vsync_tick(i82786_t *dev)
{
    if (!dev)
        return;

    /* Loop Mode re-executes the active DP command on every VSYNC */
    if ((dev->dp_opcode & I82786_DP_LP) && !(dev->dp_opcode & I82786_DP_ECL))
        dp_execute_command(dev);

    /* Frame Interrupt counter (Manual Table 3-8: Frint = frames - 1) */
    uint16_t limit = dev->dcb[I82786_DCB_FRINT] & 0x00FFu;
    if (dev->dp_frame_cnt >= limit) {
        dev->dp_frame_cnt = 0;
        dev->dp_status |= I82786_DPSTAT_FRI;
        i82786_update_irq_bits(dev);
    } else {
        dev->dp_frame_cnt++;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_irq_pending
// Description: Query whether the combined 82786 interrupt output (BIU.DI | BIU.GI) is active.
// Parameter:   const i82786_t *dev                     device state
// Return:      int                                     1 if IRQ is asserted, 0 otherwise
//-------------------------------------------------------------------------------------------------
int i82786_irq_pending(const i82786_t *dev)
{
    if (!dev)
        return 0;
    /* Combined card IRQ: 82786 (BIU.DI | BIU.GI) OR on-board SC2661 EPCI RxRdy (when IRQIn=1) */
    if (dev->biu_ctrl & (I82786_BIU_DI | I82786_BIU_GI))
        return 1;
    if ((dev->epci_cmd & 0x04u) && dev->epci_rx_count > 0u)
        return 1;
    return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    i82786_get_cursor
// Description: Copy the current hardware cursor state (position, pattern, generation counters).
// Parameter:   const i82786_t *dev                     device state
//              i82786_cursor_t *out                    destination cursor snapshot
// Return:      void                                    no return
//-------------------------------------------------------------------------------------------------
void i82786_get_cursor(const i82786_t *dev, i82786_cursor_t *out)
{
    if (!dev || !out)
        return;
    *out = dev->cursor;
}
