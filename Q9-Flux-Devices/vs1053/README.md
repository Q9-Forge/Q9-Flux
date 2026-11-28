# Q9-Devices-vs1053

Emulation des **VLSI Solution VS1053b** Audio-Decoders fuer **Q9-Flux** (`Q9-Flux-68k`): MP3 und WAV
in Hardware, wie bei den MP3-Nachruestungen der spaeten 90er (VS10xx, MAS3507D). Der 68k schiebt nur
die Datei-Bytes in den Chip; das Dekodieren passiert im Chip, also hier auf dem Wirt (minimp3).

## Umfang

- 16 SCI-Register: MODE (SM_RESET, SM_CANCEL), STATUS (Version 4), DECODE_TIME, AUDATA (Rate +
  Stereo-Bit), HDAT0/HDAT1 (MPEG-Kopf bzw. "ve" fuer WAV), VOL (0,5-dB-Schritte, 0xFE = stumm);
  BASS/CLOCKF/WRAM/AICTRL werden gespeichert, aber nicht ausgewertet
- SDI-Eingang mit 2048-Byte-Puffer und DREQ ("mindestens 32 Byte frei")
- MP3 (MPEG 1/2/2.5 Layer III, ID3v2-Tag wird uebersprungen) ueber minimp3
- RIFF-WAV (PCM 8/16 Bit, Mono/Stereo, unbekannte Chunks werden uebersprungen)
- Dateiende wie beim Chip: 2052 Fuellbytes, danach SM_CANCEL
- Umrechnung auf die Ausgaberate (`vs1053_render`), Tempo = Verbrauch der Ausgabe

Nicht nachgebildet: AAC/Ogg/WMA/MIDI, DSP-RAM/Plugins, Bass/Hoehen, Aufnahme, SPI-Timing.

## Verzeichnisstruktur

```text
vs1053/
├── Makefile
├── src/
│   ├── vs1053.h / vs1053.c   # Chip-Kern (C99, kein malloc)
│   └── minimp3_impl.c        # einzige Uebersetzungseinheit mit der minimp3-Implementierung
├── tests/
│   ├── test_vs1053.c         # Reset, SDI/DREQ, Cancel, WAV, Lautstaerke, MP3
│   └── data/sine440.mp3      # 1 s 440 Hz, 64 kbit/s Mono (ffmpeg/lame)
└── third_party/minimp3/      # minimp3 (CC0), s. Q9_VENDOR.md
```

Build & Tests: `make test`

Einbindung in den Emulator: `Q9-Flux-68k/src/devices/vs1053` (Adresse `$FFFF5000`, DREQ-IRQ Level 1,
Vektor `0x82`), Ton ueber den Host-Mischer `Q9-Flux-68k/src/devices/audioout/mixer.c`. OS-9-Treiber
`vs1053`, Deskriptor `/mp3` und Player `mp3play` im Q9-Port (`SCF/`).
