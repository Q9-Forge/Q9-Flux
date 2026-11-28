//-------------------------------------------------------------------------------------------------
// File:        i82786_regs.h
//
// Description: Register offsets, bit masks, DCB indices, and GP/DP opcodes for the Intel A82786
//              CHMOS Graphics Coprocessor (1988 User's Manual) and VCS-HRG-82786 board layout
//              (OS-9 Windows V3.3).
// Owner:       afoe / ida
// Version:     0.30
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-27| 0.10| Initial Version: BIU/GP/DP registers, DCB, GP opcodes incl. D-Step, CLUT | ida
// 26-11-27| 0.30| Align file header format with Q9-Forge repo standard                     | ida
//---------+-----+--------------------------------------------------------------------------+------
#ifndef Q9_I82786_REGS_H
#define Q9_I82786_REGS_H

//─── Standard-Kartenlayout (VCS OS-9 Windows V3.3, g.a) ─────────────────────────────────────────
#define I82786_REG_BLOCK_SIZE    0x0080u /* 128-Byte Internal Register Block                     */
#define I82786_DEFAULT_IO_OFF    0x0000u /* 82786 Internal Registers                             */
#define I82786_DEFAULT_CLUT_OFF  0x0080u /* IMS G170/G176 CLUT                                   */
#define I82786_DEFAULT_EPCI_OFF  0x00C0u /* Optionaler SC2661 EPCI                               */
#define I82786_DEFAULT_VRAM_OFF  0x0100u /* Beginn des CPU-VRAM-Fensters                         */
#define I82786_MAX_VRAM_SIZE     (4u * 1024u * 1024u) /* 22-Bit Adressraum = 4 MB                */

//─── 128-Byte Internal Register Block (Byte-Offsets, gerade) ────────────────────────────────────
/* Bus Interface Unit (BIU): 0x00 .. 0x0E */
#define I82786_REG_RELOC         0x00u   /* Internal Relocation Register                         */
#define I82786_REG_BIU_CTRL      0x04u   /* BIU Control Register                                 */
#define I82786_REG_REFRESH       0x06u   /* DRAM/VRAM Refresh Control                            */
#define I82786_REG_DRAM_CTRL     0x08u   /* DRAM/VRAM Control                                    */
#define I82786_REG_DISP_PRIO     0x0Au   /* Display Priority                                     */
#define I82786_REG_GP_PRIO       0x0Cu   /* Graphics Priority                                    */
#define I82786_REG_EXT_PRIO      0x0Eu   /* External Priority                                    */

/* Graphics Processor (GP): 0x20 .. 0x2A */
#define I82786_REG_GP_OPCODE     0x20u   /* GR0: GP Opcode / GECL                                */
#define I82786_REG_GP_PARAM1     0x22u   /* GR1: Link Address Low / Param 1                      */
#define I82786_REG_GP_PARAM2     0x24u   /* GR2: Link Address High / Param 2                     */
#define I82786_REG_GP_STATUS     0x26u   /* GSTAT: GP Status Register                            */
#define I82786_REG_GP_IPL        0x28u   /* GCIPL: Instruction Pointer Low                       */
#define I82786_REG_GP_IPH        0x2Au   /* GCIPH: Instruction Pointer High                      */

/* Display Processor (DP): 0x40 .. 0x4A */
#define I82786_REG_DP_OPCODE     0x40u   /* DP Opcode / WP / LP / ECL                            */
#define I82786_REG_DP_PARAM1     0x42u   /* DP Parameter 1                                       */
#define I82786_REG_DP_PARAM2     0x44u   /* DP Parameter 2                                       */
#define I82786_REG_DP_PARAM3     0x46u   /* DP Parameter 3                                       */
#define I82786_REG_DP_STATUS     0x48u   /* DPStatus (aktive Bits Clear-on-Read)                 */
#define I82786_REG_DP_DEFVID     0x4Au   /* Default Video Register                               */

//─── BIU Control Register (0x04) Bitmasken ──────────────────────────────────────────────────────
#define I82786_BIU_WP2           (1u << 0) /* Permanenter Schreibschutz fuer alle BIU-Register   */
#define I82786_BIU_WP1           (1u << 1) /* Schreibschutz BIU (ausser WP1/WP2)                 */
#define I82786_BIU_DI            (1u << 2) /* DP-Interrupt aktiv (nur lesbar)                    */
#define I82786_BIU_GI            (1u << 3) /* GP-Interrupt aktiv (nur lesbar)                    */
#define I82786_BIU_BCP           (1u << 4) /* 0 = 8-Bit Byte-Zugriff, 1 = 16-Bit Wort-Zugriff   */
#define I82786_BIU_WT            (1u << 5) /* Wait-State-Steuerung (80186)                       */
#define I82786_BIU_VR            (1u << 6) /* 0 = DRAM, 1 = VRAM                                 */

//─── GP Status Register (GSTAT, 0x26) Bitmasken ─────────────────────────────────────────────────
#define I82786_GSTAT_GIBMD       (1u << 0) /* Ungueltige Bitmap-Definition                       */
#define I82786_GSTAT_GCTP        (1u << 1) /* Character Trap                                     */
#define I82786_GSTAT_GBMOV       (1u << 2) /* Geometrischer Clip-Ueberlauf                       */
#define I82786_GSTAT_GBCOV       (1u << 3) /* BitBlt/CharBlt Clip-Ueberlauf                      */
#define I82786_GSTAT_GPSC        (1u << 4) /* Pick erfolgreich                                   */
#define I82786_GSTAT_GINT        (1u << 5) /* INTR_GEN Interrupt                                 */
#define I82786_GSTAT_GRCD        (1u << 6) /* Ungueltiger / reservierter Opcode                  */
#define I82786_GSTAT_GPOLL       (1u << 7) /* GP im Poll-Zustand (1 nach Reset)                  */

//─── DP Opcode Register (0x40) Flags & Opcodes ──────────────────────────────────────────────────
#define I82786_DP_ECL            (1u << 0) /* End of Command List                                */
#define I82786_DP_LP             (1u << 1) /* Loop Mode (Neuausfuehrung bei jedem VSYNC)         */
#define I82786_DP_WP             (1u << 2) /* Schreibschutz fuer CRT-Timing-Register             */

#define I82786_DP_OP_LD_REG      0x04u     /* Einzelnes DCB-Register laden                       */
#define I82786_DP_OP_LD_ALL      0x05u     /* Alle 42 DCB-Register aus VRAM laden                */
#define I82786_DP_OP_DMP_REG     0x06u     /* Einzelnes DCB-Register auslesen                    */
#define I82786_DP_OP_DMP_ALL     0x07u     /* Alle 42 DCB-Register ins VRAM schreiben            */

//─── DP Status Register (DPStatus, 0x48) Bitmasken ──────────────────────────────────────────────
#define I82786_DPSTAT_ECL        (1u << 0) /* End of Command List                                */
#define I82786_DPSTAT_ODD        (1u << 1) /* Ungerades Halbbild                                 */
#define I82786_DPSTAT_EVN        (1u << 2) /* Gerades Halbbild                                   */
#define I82786_DPSTAT_BLK        (1u << 3) /* Austastluecke aktiv                                */
#define I82786_DPSTAT_FMT        (1u << 4) /* FIFO leer                                          */
#define I82786_DPSTAT_RSV5       (1u << 5) /* Reserviert                                         */
#define I82786_DPSTAT_RCD        (1u << 6) /* Unbekannter / reservierter Befehl                  */
#define I82786_DPSTAT_FRI        (1u << 7) /* Frame-Interrupt                                    */

//─── Display Control Block (DCB): 42 Worte (Index 0x00 .. 0x29) ─────────────────────────────────
#define I82786_DCB_WORDS         42u

#define I82786_DCB_VSTAT         0x00u     /* Video Status (CsrOn, DspOn)                        */
#define I82786_DCB_INTMSK        0x01u     /* DP Interrupt Mask (0 = freigegeben)                */
#define I82786_DCB_FRINT         0x02u     /* Frame-Interrupt-Teiler (n - 1)                     */
#define I82786_DCB_RSV03         0x03u
#define I82786_DCB_RSV04         0x04u
#define I82786_DCB_CRTMODE       0x05u     /* IL(2), W(1), S(1), B(1), AA(2)                     */
#define I82786_DCB_HSYNC_STP     0x06u     /* CRT-Timing (durch WP geschuetzt)                   */
#define I82786_DCB_HFLD_STRT     0x07u
#define I82786_DCB_HFLD_STP      0x08u
#define I82786_DCB_LINE_LEN      0x09u
#define I82786_DCB_VSYNC_STP     0x0Au
#define I82786_DCB_VFLD_STRT     0x0Bu
#define I82786_DCB_VFLD_STP      0x0Cu
#define I82786_DCB_FRAME_LEN     0x0Du     /* Ende CRT-Timing (durch WP geschuetzt)              */
#define I82786_DCB_DSC_PTR_L     0x0Eu     /* Strip-Descriptor-Zeiger Low                        */
#define I82786_DCB_DSC_PTR_H     0x0Fu     /* Strip-Descriptor-Zeiger High                       */
#define I82786_DCB_RSV10         0x10u
#define I82786_DCB_ZOOM          0x11u     /* ZoomX (Low-Byte), ZoomY (High-Byte)                */
#define I82786_DCB_FLD_COLOR     0x12u     /* Hintergrund- / Field-Farbe                         */
#define I82786_DCB_BDR_COLOR     0x13u     /* Fensterrahmen-Farbe (Border)                       */
#define I82786_DCB_PAD_1BPP      0x14u     /* 1-bpp Pad-Bits                                     */
#define I82786_DCB_PAD_2BPP      0x15u     /* 2-bpp Pad-Bits                                     */
#define I82786_DCB_PAD_4BPP      0x16u     /* 4-bpp Pad-Bits                                     */
#define I82786_DCB_CSR_MODE      0x17u     /* CsrStyle (High-Byte), CsrPad (Low-Byte)            */
#define I82786_DCB_CSR_X         0x18u     /* Cursor X-Position                                  */
#define I82786_DCB_CSR_Y         0x19u     /* Cursor Y-Position                                  */
#define I82786_DCB_CSR_PAT0      0x1Au     /* Cursor-Muster 0..15 (0x1A..0x29)                   */

/* VStat Bits (DCB 0x00) */
#define I82786_VSTAT_DSPON       (1u << 0) /* Bildschirmausgabe aktiv                            */
#define I82786_VSTAT_CSRON       (1u << 1) /* Hardware-Cursor aktiv                              */

/* CsrMode / CsrStyle Bits (DCB 0x17, High-Byte Bits 15..8) */
#define I82786_CSR_SIZE_16       (1u << 15) /* 0 = 8x8, 1 = 16x16 Block-Cursor                   */
#define I82786_CSR_CROSSHAIR     (1u << 14) /* 0 = Block-Cursor, 1 = Fadenkreuz                  */
#define I82786_CSR_TRANSPARENT   (1u << 13) /* 1 = 0-Bits transparent, 0 = deckend               */

//─── Strip- & Tile-Descriptor-Bitmasken (Intel Manual Fig. 3-6 & Table 3-1) ─────────────────────
#define I82786_STRIP_MAX_TILES   16u       /* Max. 16 Tiles pro Strip (horizontal)               */
#define I82786_STRIP_C_BIT       (1u << 15)/* Rest des Bildschirms mit FldColor fuellen          */

#define I82786_TILE_BORDER_T     (1u << 15)/* Oberer 1-px Rahmen                                 */
#define I82786_TILE_BORDER_B     (1u << 14)/* Unterer 1-px Rahmen                                */
#define I82786_TILE_BORDER_L     (1u << 13)/* Linker 1-px Rahmen                                 */
#define I82786_TILE_BORDER_R     (1u << 12)/* Rechter 1-px Rahmen                                */
#define I82786_TILE_ZOOM         (1u << 1) /* ZoomX/ZoomY fuer dieses Tile aktiv                 */
#define I82786_TILE_FIELD        (1u << 0) /* 1 = reines Hintergrund-Tile (FldColor)             */

//─── GP Command Opcodes (High-Byte Bits 15..8; Bit 0 = GECL / Halt) ─────────────────────────────
#define I82786_GP_GECL           0x0001u

#define I82786_GP_OP_LINK        0x02u
#define I82786_GP_OP_NOP         0x03u
#define I82786_GP_OP_TEX_O       0x06u
#define I82786_GP_OP_TEX_T       0x07u
#define I82786_GP_OP_CHARSET_W   0x0Au
#define I82786_GP_OP_CHARSET_B   0x0Bu
#define I82786_GP_OP_INTR_GEN    0x0Eu
#define I82786_GP_OP_CALL        0x0Fu
#define I82786_GP_OP_RETURN      0x17u
#define I82786_GP_OP_DEF_BITMAP  0x1Au
#define I82786_GP_OP_DUMP_REG    0x29u
#define I82786_GP_OP_LOAD_REG    0x34u
#define I82786_GP_OP_DEF_COLORS  0x3Du
#define I82786_GP_OP_DEF_LOG_OP  0x41u
#define I82786_GP_OP_ENTER_PICK  0x44u
#define I82786_GP_OP_EXIT_PICK   0x45u
#define I82786_GP_OP_DEF_CLIP    0x46u
#define I82786_GP_OP_DEF_CSPACE  0x4Du
#define I82786_GP_OP_DEF_CORIENT 0x4Eu
#define I82786_GP_OP_ABS_MOV     0x4Fu
#define I82786_GP_OP_REL_MOV     0x52u
#define I82786_GP_OP_POINT       0x53u
#define I82786_GP_OP_LINE        0x54u
#define I82786_GP_OP_LINE_OE     0x55u     /* D-Step: Linie ohne Endpunkt                        */
#define I82786_GP_OP_RECT        0x58u
#define I82786_GP_OP_BIT_BLT     0x64u
#define I82786_GP_OP_ARC_EX      0x68u
#define I82786_GP_OP_ARC_IN      0x69u
#define I82786_GP_OP_POLYGON     0x73u
#define I82786_GP_OP_POLYLINE    0x74u
#define I82786_GP_OP_CIRCLE      0x8Eu
#define I82786_GP_OP_CHAR_O      0xA6u
#define I82786_GP_OP_CHAR_T      0xA7u
#define I82786_GP_OP_BIT_BLT_M   0xAEu
#define I82786_GP_OP_INCR_POINT  0xB4u
#define I82786_GP_OP_SCAN_LINES  0xBAu
#define I82786_GP_OP_BIT_BLT_E   0xD4u     /* D-Step: 1-bpp -> N-bpp deckend                     */
#define I82786_GP_OP_BIT_BLT_T   0xD5u     /* D-Step: 1-bpp -> N-bpp transparent                 */

//─── IMS G170/G171/G176 CLUT Register-Indizes (RS1:RS0 = 0..3) ──────────────────────────────────
#define I82786_CLUT_REG_WADDR    0u        /* Palette-Schreibadresse                             */
#define I82786_CLUT_REG_DATA     1u        /* Palette-RGB-Daten (Auto-Increment)                 */
#define I82786_CLUT_REG_MASK     2u        /* Pixel-Lesemaske                                    */
#define I82786_CLUT_REG_RADDR    3u        /* Palette-Leseadresse                                */

#endif /* Q9_I82786_REGS_H */
//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF i82786_regs.h                                                                      Ver. 1.00
//────────────────────────────────────────────────────────────────────────────────────────────────
