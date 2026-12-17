# Q9-Flux

*English version: [README.md](README.md)*

Q9-Flux ist die Emulator- und Hardware-Virtualisierungsprojektfamilie für
Q9.

## Komponenten

- `Q9-Flux-68k/` — 68000-/OS-9-Emulator und Board-Modell
- `Q9-Flux-x86/` — Arbeiten am x86-/OS9000-Emulator
- [Q9-Flux-PI400](Q9-Flux-PI400/) — Raspberry-Pi-400-Entwicklung mit QEMUs Pi-4B-Maschine; Q9 läuft auf dem Pi-400-Modell mit SD-Karte, Bildschirm und Tastatur (`flux-pi400 --q9`)
- `Q9-Flux-Devices/` — gemeinsame Geräteprojekte wie Q9-Frame

Die architekturabhängige Implementierung bleibt im jeweiligen
Komponentenverzeichnis. Lokale Emulator-Images, private Profile und Archive
werden ignoriert und nicht eingecheckt.

## Emulatoren abfragen

Jeder Q9-Flux-Emulator beantwortet `--q9-info`, ohne zu starten – für `q9emu`
im Q9SDK (`DEVTOOLS`). Die erste Zeile ist `q9-info 1` (Formatversion), danach
je Konfiguration eine Zeile `config <ARCH>/<NAME> <Beschreibung>`.

| Programm | Konfigurationen |
|---|---|
| `q9.exe` (Q9-Flux-68k) | `68K/CB030` |
| `flux-q9-arm64` | `ARM64/VIRT` |
| `flux-pi400` | `ARM64/PI400` |
| `flux-pizero` | `ARM32/PIZERO` |

## Lizenz

Der eigene Code von Q9-Flux steht unter der [MIT-Lizenz](LICENSE). Mehrere
eingebundene oder referenzierte Komponenten Dritter (CPU-Emulationskerne,
Netzwerkbibliotheken, QEMU als externer Prozess für Q9-Flux-x86, und
weitere) behalten ihre eigene, ursprüngliche Lizenz — die vollständige
Liste steht in [THIRD-PARTY-LICENSES_de.md](THIRD-PARTY-LICENSES_de.md).
