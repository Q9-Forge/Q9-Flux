# Intel A82786 Emulator-Device – Architektur- & Register-Spezifikation

Dieses Dokument beschreibt das Registermodell, die Ausführungsqueue (GP), das Hardware-Windowing (DP) sowie die Integration des **Intel A82786** in **Q9-Flux-68k** (inkl. VCS-HRG-82786-Kartenlayout für OS-9 Windows V3.3).

---

## 1. Karten-Speicher- & I/O-Layout (68000-Adressraum)

Das Device wird auf einer festen, über die Board-Konfiguration wählbaren Basisadresse `BASE` eingeblendet. Das interne Layout orientiert sich 1:1 an **VCS OS-9 Windows V3.3** (`GDP/IO/g.a` & `gdp2661.a`):

| Offset von `BASE` | Größe | Komponente | Beschreibung |
|---|---|---|---|
| `+$000 .. +$07F` | 128 B | **Intel 82786 Internal Register Block** | BIU (`+$00..$0E`), GP (`+$20..$2A`), DP (`+$40..$4A`) |
| `+$080 .. +$0BF` | 64 B | **CLUT (IMS G170/G171/G176)** | 256×RGB Palette (6-Bit oder 8-Bit Tiefe, per Config/Deskriptor) |
| `+$0C0 .. +$0FF` | 64 B | *(optional)* **SC2661 EPCI UART** | Serielle Maus/Tastatur-Schnittstelle der Originalkarte (`IO_Off = $C0`) |
| `+$100 .. +(VRAM_SIZE-1)` | 1–4 MB | **82786 Grafik-DRAM (Slave-Fenster)** | Linearer Zugriff der 68k-CPU auf das lokale 82786-DRAM |

**Hinweise:**
- Der 82786 adressiert intern bis zu **4 MB** (`0x000000 .. 0x3FFFFF`). Im Slave-Mode greift die 68k-CPU direkt auf das Grafik-DRAM zu; die untersten 256 Bytes (`+$000 .. +$0FF`) werden vom Registerblock, der CLUT und dem optionalen EPCI überlagert.
- **VCS-V3.3-Deskriptor `g`:** `Port` im Deskriptor kann direkt auf `BASE` gesetzt werden (oder bei `Port = 0` über eine emulierte `SlotTab` mit Kennung `GDPKenn = 7`). Standard-IRQ laut `g.a`: Vektor `$80`, IRQ-Level `2`, Priorität `1`.
- **Speicherhaltung (Q9-Grundsatz):** Kein Host-`malloc`. Das VRAM (Default 1 MB oder 2 MB, max. 4 MB) und der Scanout-Puffer werden statisch bereitgestellt (`q9_i82786_init(&dev, vram_buf, vram_cap, ...)`).

---

## 2. Bus-Interface & Endianness (68000 ↔ 82786)

Aus `GDP/DEFS/gdpcmds.def` (`GP_LINK = 0x0200`, `GP_RECT = 0x5800`, `GP_HALT = 1`, `GP_BIT_BLT_E = 0xd400`):
- **16-Bit-Wortzugriffe:** Die Datenleitungen `D15..D0` der 68k-CPU hängen **1:1 ohne Word-Swap** an `D15..D0` des 82786. Ein 68k-`move.w #$5800, (a0)` landet als 16-Bit-Wort `0x5800` im 82786-Register bzw. Grafik-DRAM.
- **22-Bit-Adressregister im 82786:** Bestehen immer aus **zwei aufeinanderfolgenden 16-Bit-Worten** (Low-Word zuerst an Offset `+0`, High-Word mit Bits 21..16 an Offset `+2`, Bit 0 = 0 / gerade Byteadresse).
- **8-Bit-Zugriffe:** Bei `BCP = 0` im BIU Control Register sind alle internen Register byte-adressierbar (in 2-Byte-Paaren); bei `BCP = 1` erfolgen 16-Bit-Wortzugriffe. Für Byte-Zugriffe im Grafik-DRAM (Bitmaps/Zeichenketten) wird das exakte Byte-Ordering noch gegen das V3.3-Treiberbinary `OBJS/gdp` verifiziert.

---

## 3. Intel 82786 – 128-Byte Internal Register Block

Alle internen Register sind 16 Bit breit und liegen an geraden Offsets ab `BASE + $00` (nach Reset bzw. gemäß BIU Relocation Register):

### 3.1 Bus Interface Unit (BIU): `+$00 .. +$0E`

| Offset | Register | Beschreibung / Wichtige Bits |
|---|---|---|
| `+$00` | **Internal Relocation** | Bit 15..1: Base Address (obere 15 Bit der 128-B-Blockadresse); Bit 0: `MIO` (1 = Memory, 0 = I/O) |
| `+$02` | **Reserved** | 0 |
| `+$04` | **BIU Control** | `VR` (VRAM), `WT` (Wait), `BCP` (Byte/Word Register Access), `GI` (GP Interrupt pending), `DI` (DP Interrupt pending), `WP1`, `WP2` |
| `+$06` | **DRAM/VRAM Refresh Control** | Refresh-Timer-Teiler (V3.3 `g.a`: `18` für 15,2 µs) |
| `+$08` | **DRAM/VRAM Control** | `RW1:0`, `DC1:0`, `HT2:0` – definiert DRAM-Größe/Grenze zwischen Grafik-RAM und externem System-RAM |
| `+$0A` | **Display Priority** | `FPL` (First Priority Level), `SPL` (Second Priority Level) |
| `+$0C` | **Graphics Priority** | `FPL`, `SPL` |
| `+$0E` | **External Priority** | `FPL` |
| `+$10..$1E` | **Reserved** | 0 |

### 3.2 Graphics Processor (GP): `+$20 .. +$2A`

| Offset | Register | Beschreibung |
|---|---|---|
| `+$20` | **GR0 – GP Opcode** | Bit 15..8: Opcode; Bit 0: `GECL` (End of Command List / Poll-Steuerung) |
| `+$22` | **GR1 – GP Parameter 1** | Link Address (Lower 16 Bit) / Parameter |
| `+$24` | **GR2 – GP Parameter 2** | Link Address (Upper 6 Bit, Bits 5..0) / Parameter |
| `+$26` | **GSTAT – GP Status** | Bit 7: `GPOLL`, Bit 6: `GRCD` (Illegal Opcode), Bit 5: `GINT` (`INTR_GEN`), Bit 4: `GPSC` (Pick Success), Bit 3: `GBCOV` (BitBlt Clip Overflow), Bit 2: `GBMOV` (Geom Clip Overflow), Bit 1: `GCTP` (Char Trap), Bit 0: `GIBMD` (Illegal Bitmap Def) |
| `+$28` | **GCIPL – Instruction Ptr Low** | Untere 16 Bit des 22-Bit GP Instruction Pointers (`GCIP`) |
| `+$2A` | **GCIPH – Instruction Ptr High** | Obere 6 Bit des 22-Bit `GCIP` |
| `+$2C..$3E` | **Reserved** | 0 |

**Zusätzliche interne GP-Control- & Kontextregister** (nicht direkt gemappt, Zugriff über `LOAD_REG` / `DUMP_REG` bzw. `DEF_*`):
- Control: `GPOEM` (Poll Mask), `GIMR` (Interrupt Mask), `GSP` (Stack Pointer für `CALL`/`RETURN`), `GCNT` (Character Count)
- Kontext: Aktive Bitmap-Definition (`Base`, `Xmax`, `Ymax`, `Bpp`), Clipping-Rechteck (`Xmin`, `Ymin`, `Xmax`, `Ymax`), `FgColor`, `BgColor`, `ColorMask`, `LogicalOp` (16 Raster-Ops), `Texture` (16-Bit Muster + Opaque/Transparent), `CharSet` (Base, Breite/Höhe, Byte/Word-Modus), `CharOrient`, `CharSpace`, aktueller logischer Zeichencursor (`X`, `Y`), `PickMode`-Status.

### 3.3 Display Processor (DP): `+$40 .. +$4A`

| Offset | Register | Beschreibung |
|---|---|---|
| `+$40` | **DP Opcode** | Bit 15..8: Opcode (`04h` `LD_Reg`, `05h` `LD_All`, `06h` `Dmp_Reg`, `07h` `Dmp_All`); Bit 0: `ECL` (End of Command List) |
| `+$42` | **DP Parameter 1** | Register-Offset / Quell-/Zieladresse (Low) |
| `+$44` | **DP Parameter 2** | Register-Wert / Quell-/Zieladresse (High) |
| `+$46` | **DP Parameter 3** | Zusätzlicher Parameter |
| `+$48` | **DPStatus** | Bit 7: `FRI` (Frame IRQ), Bit 6: `RCD` (Reserved Cmd), Bit 5: Reserved, Bit 4: `FMT` (FIFO Empty), Bit 3: `BLK` (Blanking), Bit 2: `EVN` (Even Field), Bit 1: `ODD` (Odd Field), Bit 0: `ECL` (End of Command List; clear-on-read) |
| `+$4A` | **Default Video** | Video-Ausgabedaten während Blanking |
| `+$4C..$7E` | **Reserved** | 0 |

**Display Control Block (DCB – 42 Worte, intern im DP, geladen/gedumpt via `LD_Reg`/`LD_All`/`Dmp_Reg`/`Dmp_All`):**
- `00h` `VStat` (`CsrOn`, `DspOn`), `01h` `IntMsk` (bitweise Maske für `DPStatus`, `0` = enabled), `02h` `Frint` (Frame-IRQ-Teiler `n-1`), `05h` `CRTMode` (`IL`, `W`, `S`, `B`, `AA` Accelerated Video)
- `06h..0Dh`: CRT-Timing (`HSyncStp`, `HFldStrt`, `HFldStp`, `LineLen`, `VSyncStp`, `VFldStrt`, `VFldStp`, `FrameLen`)
- `0Eh..0Fh`: **Descriptor Address Pointer** (`DscPtrL`, `DscPtrH` – 22-Bit-Startadresse der Strip-Descriptor-Liste im VRAM)
- `11h`: `ZoomX`, `ZoomY`
- `12h..16h`: `FldColor`, `BdrColor`, `1BppPad`, `2BppPad`, `4BppPad`
- `17h..19h`: `CsrMode` (`CsrStyle`: Size 8×8/16×16, Crosshair, Transparent, Status/Control + `CsrPad`), `CsrXPos`, `CsrYPos`
- `1Ah..29h`: `CsrPat0..F` (16 Worte à 16 Bit Cursor-Bitmap)

---

## 4. GP-Ausführungsqueue (Command Execution & Poll State)

Die Ausführungsqueue verhält sich exakt wie die echte Hardware:
1. **Reset / Idle:** Nach Reset ist `GSTAT.GPOLL = 1` (Poll State). Der GP wartet auf einen Befehl.
2. **Start durch Host-CPU:** Die CPU schreibt eine Befehlsliste ins Grafik-DRAM (mit abschließendem `HALT`-Bit `GECL = 1` oder `LINK`) und schreibt `GP_LINK` (`0x0200`) + 22-Bit-Startadresse in `GR0`/`GR1`/`GR2` (und setzt `GECL = 0`).
3. **Abarbeitung:** Der GP verlässt den Poll State (`GPOLL = 0`), lädt `GCIP` mit der Link-Adresse und führt die Befehle sequentiell aus dem Grafik-DRAM aus:
   - `LINK` (`0x02xx`): Verzweigt `GCIP` auf nächste Befehlsliste.
   - `CALL` (`0x0Fxx`) / `RETURN` (`0x17xx`): Unterprogramm-Aufrufe über `GSP` im Grafik-DRAM.
   - `GECL = 1` (Bit 0 im Opcode-Wort, z. B. `GP_HALT = 0x0001`): Beendet die Liste, setzt `GSTAT.GPOLL = 1`.
   - `INTR_GEN` (`0x0Exx`): Setzt `GSTAT.GINT = 1` und löst – falls in `GIMR` freigegeben – über `BIU.GI` einen Host-IRQ aus.
4. **Emulator-Scheduling:** Die Ausführung erfolgt in deterministischen Budgets pro Emulator-Slice / `poll()` (oder wahlweise begrenzt pro CPU-Schritt-Block), sodass sowohl Busy-Polling auf `GSTAT.GPOLL` als auch Interrupt-Synchronisation (`INTR_GEN`) ohne Deadlocks und realitätsnah funktionieren.

### Unterstützte GP-Befehle (Appendix C + D-Step aus `gdpcmds.def`)
- **Steuerung & Register:** `LINK` (`02h`), `NOP` (`03h`), `INTR_GEN` (`0Eh`), `CALL` (`0Fh`), `RETURN` (`17h`), `DUMP_REG` (`29h`), `LOAD_REG` (`34h`), `HALT` (`GECL=1`)
- **Kontext & Pick:** `DEF_TEXTURE_O` (`06h`), `DEF_TEXTURE_T` (`07h`), `DEF_CHAR_SET_W` (`0Ah`), `DEF_CHAR_SET_B` (`0Bh`), `DEF_BITMAP` (`1Ah`), `DEF_COLORS` (`3Dh`), `DEF_LOGICAL_OP` (`41h`), `ENTER_PICK` (`44h`), `EXIT_PICK` (`45h`), `DEF_CLIP_RECT` (`46h`), `DEF_CHAR_SPACE` (`4Dh`), `DEF_CHAR_ORIENT` (`4Eh`)
- **Zeichen- & Blit-Befehle:** `ABS_MOV` (`4Fh`), `REL_MOV` (`52h`), `POINT` (`53h`), `LINE` (`54h`), `LINE_OE` (`55h`, ohne Endpunkt), `RECT` (`58h`), `BIT_BLT` (`64h`), `ARC_EX` (`68h`), `ARC_IN` (`69h`), `POLYGON` (`73h`), `POLYLINE` (`74h`), `CIRCLE` (`8Eh`), `CHAR_O` (`A6h`), `CHAR_T` (`A7h`), `BIT_BLT_M` (`AEh`), `INCR_POINT` (`B4h`), `SCAN_LINES` (`BAh`)
- **D-Step-Erweiterungen:** `EBITBLT` / `BIT_BLT_E` (`D4h`, 1 bpp → N bpp opaque), `BIT_BLT_T` (`D5h`, 1 bpp → N bpp transparent)

---

## 5. Display Processor (DP) – Hardware-Windowing & Host-Ausgabe

### 5.1 Strip- & Tile-Descriptor-Komposition
Bei aktiviertem Display (`VStat.DspOn = 1`) liest der DP ab `DscPtr` die verkettete Liste von **Strip Descriptors** aus dem Grafik-DRAM:
- Jeder **Strip** deckt eine vertikale Gruppe von Scanlines ab und enthält bis zu **16 Tile Descriptors** nebeneinander.
- Jeder **Tile Descriptor** (6 Worte) verweist auf einen rechteckigen Ausschnitt einer beliebigen Bitmap im Grafik-DRAM (mit eigener Startadresse, Stride, Bittiefe 1/2/4/8 bpp, `Zoom`, `Field`-Flag, `TBLR`-Border-Flags und `Window Status` Bits).
- Bereiche ohne Tile (oder ab dem `C`-Bit) werden mit `FldColor` gefüllt; aktivierte Tile-Ränder erhalten einen 1-px Rahmen in `BdrColor`.
- Zum Schluss wird – falls `VStat.CsrOn = 1` – der Hardware-Cursor (`8×8`, `16×16` oder `Crosshair` an `CsrXPos`/`CsrYPos`) überlagert.

### 5.2 Anbindung an `videobridge` (Remote-Viewer / Q9-Frame) & Hardware-Cursor
Um sowohl **100 % Hardware-Windowing** (Fenster verschieben ohne Pixel-Kopie im VRAM) als auch eine **flüssige Mausdarstellung** im TCP-Remote-Viewer zu erreichen:
1. Der DP rendert beim Frame-Tick (`q9_device_poll()`, gedrosselt auf die konfigurierte Bildwiederholrate z. B. 30/60 Hz) die aktuelle Strip-Liste in eine **statische 8-bpp-Ergebnis-Bitmap** (`scanout_buf`, Größe aus `HFldStp - HFldStrt` × `VFldStp - VFldStrt`, z. B. `768×512`).
2. Beim Schreiben in `scanout_buf` wird direkt gegen den vorherigen Frame verglichen; dabei werden **Min/Max X und Y** (bzw. bis zu 16 Dirty-Rects analog `framebuf.h`) erfasst. Nur tatsächlich geänderte Bereiche werden über `videobridge` übertragen (Schreibzugriffe in unsichtbare Offscreen-Bitmaps erzeugen 0 Bytes Netzlast).
3. **Getrennter Hardware-Cursor (Mauszeiger):** Da der 82786 den Cursor als eigenständiges Hardware-Sprite führt (`VStat.CsrOn`, `CsrMode`, `CsrXPos`, `CsrYPos`, `CsrPat0..F`), wird er primär **nicht** in `scanout_buf` eingebrannt, sondern über separate, kompakte Telegramme an den `Q9-Frame`-Client geschickt (`Q9_CURSOR_SHAPE = 10` bei Muster-/Farbänderung, `Q9_CURSOR_POS = 11` bei Bewegung/Sichtbarkeit) und lokal im Client als Overlay gezeichnet. Per Konfigurationsflag (`sw_cursor`) bleibt ein Fallback-Einzeichnen in `scanout_buf` für ältere Clients jederzeit möglich.
4. Parallel erzeugt der DP-Frame-Tick das `DPStatus.FRI` (Frame-Interrupt alle `Frint + 1` Frames) sowie `BLK`/`EVN`/`ODD`-Statusbits.

---

## 6. Implementierungsplan (Stufen)

| Stufe | Inhalt | Abnahmekriterium |
|---|---|---|
| **1. Kern, BIU & VRAM** | `i82786.h/.c` mit `q9_device_vtable_t`, 128-B Internal Register Block, Relocation/Control-Register, 1–4 MB statisches VRAM-Fenster, CLUT (`+$80`), Unit-Tests für Register Read/Write & IRQ-Logik | Register- und VRAM-Tests grün; Device in `Q9-Flux-68k` an fester Basisadresse ansprechbar |
| **2. DP & Strip-Windowing + Remote-Viewer** | DP-Kommandos (`LD_Reg`/`LD_All`/`Dmp_Reg`/`Dmp_All`), 42-Wort DCB, Strip-/Tile-Kompositor (1/2/4/8 bpp, Borders, Field-Color, Zoom, Cursor), Frame-IRQ (`FRI`), Anbindung an `videobridge` | Testprogramm zeigt mehrere überlappende Hardware-Windows + Cursor live im Q9-Frame Remote-Viewer |
| **3. GP Command Queue & Kernbefehle** | `GCIP`, `GSTAT`/`GPOLL`, `LINK`/`CALL`/`RETURN`/`HALT`/`INTR_GEN`, `LOAD_REG`/`DUMP_REG`, `DEF_*`, `POINT`, `LINE`/`LINE_OE`, `RECT`, `BIT_BLT`/`BIT_BLT_M`, `BIT_BLT_E`/`T`, `CHAR_O`/`T` | Synthetische Command-Lists + VCS `gdp` Initialisierung & Basis-Zeichenoperationen laufen |
| **4. Vollständiger GP & VCS OS-9 Windows V3.3** | `CIRCLE`, `ARC_IN`/`ARC_EX`, `POLYGON`, `POLYLINE`, `INCR_POINT`, `SCAN_LINES`, `PICK`-Mode, Byte-Ordering-Feinschliff gegen `OBJS/gdp`, Integrationstest mit `wman`/`gdp`/`lclut`/`iconman` | Echtes VCS OS-9 Windows V3.3 bootet auf `Q9-Flux-68k` und rendert Fenster im Remote-Viewer |
