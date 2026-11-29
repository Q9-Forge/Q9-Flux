# Q9-Devices-ym2151

Emulation des **Yamaha YM2151 (OPM)** FM-Soundchips fuer **Q9-Flux** (`Q9-Flux-68k`). Der Chip sass in
68000-Systemen der 80er (Sharp X68000, Sega- und Capcom-Automaten) und liefert dort den typischen
Arcade-Klang: harmonische FM-Musik und Spiel-Effekte.

## Umfang

- 8 Stimmen mit je 4 Operatoren, 8 Algorithmen, Feedback auf M1
- Huellkurven (AR/D1R/D1L/D2R/RR, Key-Scaling), Tonhoehe ueber Keycode + Keyfraction, DT1/DT2
- LFO (Saege/Rechteck/Dreieck/Rauschen) fuer Vibrato (PM) und Tremolo (AM)
- Rauschen auf Kanal 8 (ersetzt C2)
- Timer A/B mit Flags und IRQ, Stereo-Ausgabe (L/R je Kanal)
- Umrechnung von der Chip-Rate (Takt / 64, 55,9 kHz) auf eine Ausgaberate (`ym2151_render`)

Nicht nachgebildet: CSM-Modus, die Ausgangspins CT1/CT2, das BUSY-Flag (Schreiben wirkt sofort).
Die Rechnung folgt dem dokumentierten Aufbau (Log-Sinus-/Exponential-Tabellen, 10-Bit-Daempfung), ist
aber nicht bitgenau.

## Verzeichnisstruktur

```text
ym2151/
├── Makefile
├── src/
│   ├── ym2151.h           # Oeffentliche C99-API (statisch, kein malloc)
│   ├── ym2151.c           # Operatoren, Algorithmen, Huellkurven, LFO, Rauschen, Timer
│   └── ym2151_tables.h    # ROM-Tabellen (erzeugt von tools/gen_tables.py, kein libm noetig)
├── tests/
│   └── test_ym2151.c      # Tonhoehe, Pegel, Panorama, Huellkurven, Timer, Rauschen, LFO
└── tools/
    └── gen_tables.py      # erzeugt src/ym2151_tables.h
```

Build & Tests: `make test`

Einbindung in den Emulator: `Q9-Flux-68k/src/devices/ym2151` (Adresse `$FFFFB000`, IRQ Level 1,
Vektor `0x81`), Tonausgabe ueber `Q9-Flux-68k/src/devices/audioout`. Hoerdemo: `make demo-ym2151` in
`Q9-Flux-68k`.

## Referenzen

- Yamaha *YM2151 Application Manual*
- Oeffentliche Chip-Analysen und Emulationen (u.a. ymfm, Nuked-OPM) als Vergleich fuer Tabellen und
  Huellkurvenverlauf
