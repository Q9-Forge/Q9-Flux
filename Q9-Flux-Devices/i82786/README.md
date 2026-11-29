# Q9-Devices-i82786

Emulation des **Intel A82786 CHMOS Graphics Coprocessor** (inkl. optionalem VCS-HRG-82786-Kartenlayout mit CLUT und VRAM-Fenster) für **Q9-Flux** (`Q9-Flux-68k`).

## Zielsetzung

- **Volle Registerkompatibilität** zum Intel 82786 (128-Byte Internal Register Block: BIU, GP, DP) inkl. aller 42 Display-Control-Block-Register und GP-Kontextregister.
- **Originalgetreue Ausführungsqueue (Graphics Processor):** Abarbeitung der Befehlslisten im Grafik-DRAM über den GP Instruction Pointer (`GCIP`), `LINK`, `CALL`/`RETURN`, `HALT` (`GECL`), `GSTAT`-Poll-Zustand und `INTR_GEN`-Interrupts – inkl. der D-Step-Erweiterungen (`BIT_BLT_E`, `BIT_BLT_T`, `LINE_OE`).
- **Hardware-Windowing (Display Processor):** Vollständige Auswertung von Strip- & Tile-Descriptoren (bis zu 16 Tiles pro Scanline, unbegrenzt vertikal, 1-px Borders, Field-Color, 1/2/4/8 bpp Pad-Bits, Zoom, 8×8 / 16×16 / Crosshair Hardware-Cursor).
- **Kompatibilität zu VCS OS-9 Windows V3.3 (1991):** Echte 68k-OS-9-Software (`wman`, `gdp`/`gdp20`, `g`, `lclut`, `iconman`, SCF-Bitmap-Fenster) soll direkt gegen das emulierte Device laufen.
- **Host- & Remote-Anzeige:** Scanout-Komposition des DP in eine statische Ergebnis-Bitmap mit Dirty-Rects zur direkten Ausgabe über die bestehende `videobridge` (TCP / Q9-Frame Remote-Viewer).

## Verzeichnisstruktur

```text
i82786/
├── Makefile
├── README.md
├── docs/
│   └── ARCHITECTURE.md        # Registermodell, Command Queue, DP-Windowing, Stufenplan
├── src/
│   ├── i82786_regs.h          # 128-B Registerblock, DCB, GP/DP-Opcodes, CLUT
│   ├── i82786.h               # Oeffentliche C99-API (statisch, kein malloc)
│   └── i82786.c               # BIU, Register, DP LD/DMP, IRQ, CLUT, VRAM
└── tests/
    └── test_i82786_stage1.c   # Unit-Tests fuer Stufe 1
```

Build & Tests: `make test`

## Referenzen

- Intel *82786 Graphics Coprocessor User's Manual* (1988)
- Intel *231676-002 82786 Preliminary Data Sheet* (Nov 1986), *AP-259*, *AP-270*
- VCS OS-9 Windows V3.3 (1991) — `GDP/IO/g.a`, `GDP/DEFS/gdp.d`, `GDP/DEFS/gdpcmds.def`, `GDP/IO/OBJS/gdp` & `wman`
- `Q9-Flux-68k` Device-API (`src/kernel/devreg.h`, `src/devices/framebuf/framebuf.h`, `src/devices/videobridge/videobridge.h`)
