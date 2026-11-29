# Q9-Devices-lmc1992

Klangregler fuer **Q9-Flux** (`Q9-Flux-68k`) nach dem Vorbild des **National LMC1992** (Atari STE):
Gesamtlautstaerke -80..0 dB, links/rechts -40..0 dB, Baesse und Hoehen -12..+12 dB (alles in
2-dB-Schritten) und Quellenwahl. Der echte Chip ist analog; hier bearbeitet er die digitale Summe des
Host-Mischers.

Statt der seriellen MICROWIRE-Schnittstelle des STE hat er je Funktion ein Byte-Register:

| Register | Bedeutung | Werte |
|---|---|---|
| 0 | Gesamtlautstaerke | 0..40 (40 = 0 dB) |
| 1 / 2 | links / rechts | 0..20 (20 = 0 dB) |
| 3 / 4 | Baesse / Hoehen | 0..12 (6 = linear) |
| 5 | Quellenwahl | Bit 0 YM2151, Bit 1 VS1053b, Bit 2 Sample-Chip |

Filter: erster Ordnung (Kuhschwanz), Baesse um 150 Hz, Hoehen um 6 kHz. Der Kern braucht kein libm.

Build & Tests: `make test`. Einbindung in den Emulator: `Q9-Flux-68k/src/devices/lmc1992` (Adresse
`$FFFF6000`, kein IRQ). OS-9: Treiber `lmc1992`, Deskriptor `/mix`, Kommando `mixer` im Q9-Port.
