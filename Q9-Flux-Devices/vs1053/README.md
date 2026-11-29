# Q9-Devices-vs1053

Emulation des **VLSI Solution VS1053b** Audio-Decoders fuer **Q9-Flux** (`Q9-Flux-68k`): MP3, WAV und
FLAC in Hardware, wie bei den MP3-Nachruestungen der spaeten 90er (VS10xx, MAS3507D). Der 68k schiebt
nur die Datei-Bytes in den Chip; das Dekodieren passiert im Chip, also hier auf dem Wirt (minimp3,
eigener FLAC-Decoder).

## Umfang

- 16 SCI-Register: MODE (SM_RESET, SM_CANCEL), STATUS (Version 4), DECODE_TIME, AUDATA (Rate +
  Stereo-Bit), HDAT0/HDAT1 (MPEG-Kopf, "ve" fuer WAV, "fL" fuer FLAC), VOL (0,5-dB-Schritte,
  0xFE = stumm);
  BASS/CLOCKF/WRAM/AICTRL werden gespeichert, aber nicht ausgewertet
- SDI-Eingang mit 2048-Byte-Puffer und DREQ ("mindestens 32 Byte frei")
- MP3 (MPEG 1/2/2.5 Layer III) ueber minimp3; ein ID3v2-Tag vor MP3, WAV oder FLAC wird uebersprungen
- RIFF-WAV (PCM 8/16 Bit, Mono/Stereo, unbekannte Chunks werden uebersprungen)
- FLAC wie beim echten Chip mit geladenem VLSI-FLAC-Patch (hier immer vorhanden), `src/flacdec.c`
  nach RFC 9639: alle Subframe-Arten, Rice-Restwerte mit Escape, Wasted Bits, Stereo-Dekorrelation,
  CRC-8/CRC-16 geprueft; 4..24 Bit, bis 16384 Samples pro Block, bis 8 Kanaele (die ersten zwei
  werden gespielt). Ueber 48 kHz wird mit Paarmittelwert durch 2 (88,2/96 kHz) bzw. 4 (176,4/192 kHz)
  geteilt, AUDATA meldet die geteilte Rate. Metadaten (Seektable, Tags, Coverbild, Padding) werden
  uebersprungen. Hinter dem SDI-Puffer sammelt der Chip ganze Frames in einer Stufe von etwa zwei
  Frames (STREAMINFO-Maximalgroesse), so bleibt das DREQ-Tempo nah am echten Chip.
  Geprueft bitgenau gegen den Referenzdecoder `flac -d`: 35 synthetische Dateien (8/16/24 Bit,
  Mono/Stereo, Bloecke 192..16384, LPC bis Ordnung 32) und sechs echte 96-kHz/24-Bit-Stuecke.
- Dateiende wie beim Chip: 2052 Fuellbytes, danach SM_CANCEL
- Umrechnung auf die Ausgaberate (`vs1053_render`), Tempo = Verbrauch der Ausgabe

Nicht nachgebildet: AAC/Ogg/WMA/MIDI, DSP-RAM/Plugins, Bass/Hoehen, Aufnahme, SPI-Timing.

## Verzeichnisstruktur

```text
vs1053/
├── Makefile
├── src/
│   ├── vs1053.h / vs1053.c   # Chip-Kern (C99, kein malloc)
│   ├── flacdec.h / flacdec.c # FLAC-Decoder (eigener Code, neu startbar bei unvollstaendigen Frames)
│   └── minimp3_impl.c        # einzige Uebersetzungseinheit mit der minimp3-Implementierung
├── tests/
│   ├── test_vs1053.c         # Reset, SDI/DREQ, Cancel, WAV, Lautstaerke, MP3, FLAC
│   └── data/
│       ├── sine440.mp3       # 1 s 440 Hz, 64 kbit/s Mono (ffmpeg/lame)
│       ├── tri48.flac        # 16 Bit/48 kHz, Samples aus Ganzzahlformel (Bit-Vergleich)
│       └── sine96.flac       # 24 Bit/96 kHz, 1 kHz (Teilung auf 48 kHz)
├── tools/make_test_flac.py   # erzeugt die FLAC-Testdateien (braucht flac)
└── third_party/minimp3/      # minimp3 (CC0), s. Q9_VENDOR.md
```

Build & Tests: `make test`

Einbindung in den Emulator: `Q9-Flux-68k/src/devices/vs1053` (Adresse `$FFFF5000`, DREQ-IRQ Level 1,
Vektor `0x82`), Ton ueber den Host-Mischer `Q9-Flux-68k/src/devices/audioout/mixer.c`. OS-9-Treiber
`vs1053`, Deskriptor `/mp3` und Player `mp3play` (MP3, WAV, FLAC) im Q9-Port (`SCF/`).
