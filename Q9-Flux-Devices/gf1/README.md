# Q9-Devices-gf1

Emulation des **Gravis UltraSound GF1** fuer **Q9-Flux** (`Q9-Flux-68k`): 32 Sample-Stimmen aus 1 MB
eigenem Speicher, gebaut fuer Tracker-Musik (MOD/S3M) mit Hardware-Mischung. Der 68k laedt die Samples
einmal in den Chip und steuert danach nur noch Tonhoehe, Lautstaerke und Anschlag.

## Umfang

- 32 Stimmen, 8-Bit-Samples (vorzeichenbehaftet), freier Start, Schleifenanfang und -ende (vorwaerts,
  Schleife, hin und her), Lineare Interpolation
- Frequenzwert (FC/1024 Samples je Mischschritt), Mischrate 617400 Hz / aktive Stimmen (14..32)
- 12-Bit-Log-Lautstaerke mit Lautstaerkerampen, Panorama in 16 Stufen
- Timer 1 (80 us) und Timer 2 (320 us) mit IRQ und Quittung ueber Register $45, AdLib-artige
  Steuerung ueber 2X8/2X9
- Wave- und Ramp-IRQs mit dem IRQ-Quellregister $8F
- DRAM-Zugriff ueber Register $43/$44 und Port 3X7

Nicht nachgebildet: 16-Bit-Samples, DMA, MIDI, Joystick, Aufnahme.

## Verzeichnisstruktur

```text
gf1/
├── Makefile
├── src/gf1.h, src/gf1.c       # Chip-Kern (C99, kein malloc, DRAM im Zustand)
├── tests/test_gf1.c           # DRAM, Tonhoehe, Schleifen, Lautstaerke, Panorama, Timer, IRQs, Rampen
└── tools/make_test_mod.py     # erzeugt test.mod fuer den OS-9-Player modplay
```

Build & Tests: `make test`. Einbindung in den Emulator: `Q9-Flux-68k/src/devices/gf1` (Adresse
`$FFFF7000`, IRQ Level 1, Vektor `0x83`). OS-9: Treiber `gf1`, Deskriptor `/gus`, Player `modplay` im
Q9-Port.
