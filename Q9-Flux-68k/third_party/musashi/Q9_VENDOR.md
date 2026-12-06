# Musashi — Vendor-Notiz

**Quelle**: https://github.com/kstenerud/Musashi (Commit `313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd`, 2026-03-08)
**Lizenz**: MIT (Text direkt in `m68k.h` und den anderen Quelldateien, Copyright Karl Stenerud —
kein "nur nicht-kommerziell", das war eine ältere Fassung, siehe PROJECT.md Entscheidung E12)
**Vendoriert**: 2026-07-04

## Was ist hier drin (minimal, analog zu `third_party/wasm3/`)

Nur der Kern-Interpreter + Codegenerator + Softfloat-Unterbau — kein Disassembler
(`m68kdasm.c`), keine Testtreiber/Beispiele aus dem Originalrepo:

- `m68k.h`, `m68kconf.h` — öffentliche API + Konfiguration
- `m68kcpu.c/.h`, `m68kfpu.c`, `m68kmmu.h` — CPU-Kern
- `m68kmake.c`, `m68k_in.c` — Codegenerator: `m68kmake` liest `m68k_in.c` und erzeugt
  `m68kops.c`/`m68kops.h` (1967 Opcode-Handler aus 518 Primitiven) — **das sind
  Build-Artefakte, nicht Teil dieses Vendor-Verzeichnisses**, werden vom Makefile
  zur Bauzeit erzeugt (analog zum wasm3-Muster mit generierten .o-Dateien)
- `softfloat/` — Gleitkomma-Unterbau, den `m68kfpu.c` braucht

## Sanity-Check (2026-07-04, vor dem Commit)

Alle drei Kern-Übersetzungseinheiten kompilieren einzeln fehlerfrei (gcc -std=c99):
`m68kcpu.c`, `m68kops.c` (generiert), `softfloat/softfloat.c`. Noch NICHT in den
Q9-Makefile-Build integriert — das ist Teil des ersten Schritts der neuen Phase 5
(ARBEITSPLAN.md).

## Bewusste Wahl: 68030 als Ziel-CPU-Typ

Die reale Zielhardware (MC68EN360/QUICC) hat einen CPU32+-Kern, den Musashi nicht
kennt. Entscheidung E12 (PROJECT.md): 68030 als nächstliegender, gut unterstützter
Musashi-Typ — MMU bleibt einfach ungenutzt (kein PMOVE im generierten Code). Damit
das später nicht die Tür zur echten CPU32-Hardware zuschlägt: Der von uns
compilierte 68k-Code (vbcc) sollte sich auf einen gemeinsamen, konservativen
Befehlssatz beschränken, nicht auf 68030-exklusive Features verlassen.

## Q9-eigene Änderungen am Vendor-Code (2026-07-05, Schritt 5.4)

Beim ersten Boot des echten Microware-Q9-Board-ROMs (OS-9/68K mit ssm851) stießen wir
auf mehrere Lücken in Musashis FPU-/MMU-/Interrupt-Emulation. Alle Änderungen sind
im Code mit `Q9` markiert und bewusst minimal-invasiv (MIT-Lizenz erlaubt
Modifikation; Upstream-tauglich, falls je gewünscht):

1. **`m68kfpu.c` — FRESTORE/FSAVE-Adressierungsarten ergänzt**: FRESTORE `(d16,PC)`
   (Boot-ROM macht `FRESTORE nullframe(PC)` als FPU-Reset), FRESTORE `(d16,An)` und
   FSAVE `(d16,An)` (OS-9-Kernel-FPU-Kontextwechsel). Vorher: `fatalerror` → Prozess-
   Abbruch. Gleiche NULL-Frame-Logik wie die vorhandenen Modi, kein Inc/Dec noetig.
2. **`m68kmmu.h` — Root-Deskriptor DT=1 (Direct Mapping)**: Der Root-Pointer selbst
   ist der Page-Deskriptor → flache Abbildung (OS-9 bootet mit so einer 1:1-Super-
   visor-Map, bevor ssm die Tabellen aufbaut). Vorher `fatalerror` trotz Kommentar
   "should cause direct mapping".
3. **`m68kmmu.h` — vierte Tabellenebene (TID)**: Der 68851/68030-Walk hat bis zu vier
   Ebenen (A/B/C/D, TC-Felder TIA-TID) — Musashi konnte nur drei, OS-9s ssm851 nutzt
   alle vier. Table-C-Eintraege mit DT=2/3 laufen jetzt in einen D-Level-Walk statt
   in einen (falsch beschrifteten) `fatalerror`.
4. **`m68kmmu.h` — Diagnostik**: Die verbliebenen `fatalerror`-Meldungen enthalten
   jetzt Adresse/TC/SRP/CRP/SR/PC bzw. Deskriptor-Inhalt (und die "Table B"-Meldung
   im C-Zweig druckte vorher die falsche Variable).
5. **`m68kconf.h` — `M68K_EMULATE_INT_ACK` ON**: Die 68681-DUART des Q9-Board liefert
   ihren Vektor (IVR, z.B. 0x50) im IACK-Zyklus — der OS-9-Treiber registriert
   seinen Handler auf genau diesem Vektor. Mit OFF (Default) waere alles autovektor-
   isiert und der DUART-Handler nie angesprungen. Die Vektor-Auswahl (DUART = IVR,
   Timer = Autovector) macht der Callback in `src/kernel/m68krt.c`.

Ergebnis: Das unveraenderte Microware-ROM-Image bootet OS-9/68K bis zur interaktiven
mshell (`$`-Prompt, `mdir` funktioniert) — s. ARBEITSPLAN.md 5.4.

## Q9-eigene Änderung am Vendor-Code (2026-07-10, Schritt 5.9)

6. **`m68kcpu.c`/`m68k.h` — `m68k_is_stopped(void)` neu**: schmaler Accessor, der
   zurückgibt, ob `CPU_STOPPED` (internes Flag, wird u.a. von der `STOP`-Instruktion
   gesetzt) ungleich 0 ist. Grund: OS-9 idlet im Login-Prompt per `STOP #$3000` —
   ohne diesen Accessor "verbrennt" `q9boardrun.c` die angeforderten Zyklen einer
   gestoppten CPU sofort wieder (100 % Host-CPU im Leerlauf), weil es von aussen
   keine Möglichkeit gab, den Stopp-Zustand abzufragen. Rein additiv (keine
   bestehende Funktion geändert), markiert mit `Q9`.

## Q9-eigene Änderung: 68030-PMMU (P2, in Arbeit)

7. **PMOVE TT0/TT1 und MMUSR**: 68030-TT-Register werden getrennt von
   Root-Pointern gespeichert (PRM S. 6-50), MMUSR als Wort transferiert
   (PRM S. 6-49); Reset loescht die E-Bits (MC68030UM 9.2.2). Tests in
   `test/16_test_pmmu.c`. TT-Adresstranslation, ATC/FD und Fehlerbehandlung
   beim Zugriff auf ungueltige aktive Tabellen sind noch nicht implementiert
   (P2/P3/P5/P8 nicht abgeschlossen).

8. **PMOVE-Konfigurationsfehler**: Pruefung von TC (PS und Summe der
   Indexfelder), sowie Root-DT=0; Vektor 56 mit Format-2-Rahmen und bei
   ungueltigem TC geloeschtem E-Bit (MC68030UM 8.1.10 und 9.7.5.3).
   Hosttests decken ungueltige TC/CRP/SRP bei deaktivierter PMMU ab.
   Fehler beim Zugriff auf ungueltige aktive Tabellen bleiben Teil von P5.

9. **68030-MMU-Befehle privilegiert**: User-Modus loest vor der Befehls-
   ausfuehrung die Privileg-Ausnahme aus (MC68030UM 9.8); Hosttest prueft,
   dass ein PMOVE den TT0-Inhalt dabei nicht veraendert.

## Q9-eigene Änderung: FMOVEM mit mehreren Registern (2026-12-06)

10. **`m68kfpu.c` — FMOVEM berechnet seine effektive Adresse einmal**
    (`fmovem_ea()`): Vorher wurde `<ea>` für jedes Register neu
    ausgewertet. `FMOVEM.L FPCR/FPSR/FPIAR,(d16,An)` las dadurch die
    folgenden Befehlswörter als weitere Verschiebungen, schrieb auf falsche
    Adressen und setzte den PC hinter das nächste Befehlswort; `(An)`
    schrieb alle Register auf dieselbe Stelle, `(d8,An,Xn)` und absolute
    Adressen lasen ihre Erweiterungswörter mehrfach. Der Q9-System-Kernel
    sichert beim Prozesswechsel den FPU-Kontext genau so (`FSAVE`, dann
    `FMOVEM.X FP0-FP7` und `FMOVEM.L FPCR/FPSR/FPIAR` nach `(d16,An)`).
    Folge: Der erste Prozesswechsel nach dem ersten FPU-Befehl eines
    Prozesses zerstörte Kernelspeicher bis hin zur Vektortabelle, das
    System lief danach minutenlang durch den Adressraum (sah aus wie eine
    200-fache Verlangsamung). Zugleich: Speicherreihenfolge nach M68000 PRM
    (FP0 bzw. FPCR an der niedrigsten Adresse; vorher lag FP7 unten) und
    dynamische Registerlisten (Modus 1/3, Liste in Dn). Bei `-(An)`
    überträgt `fmovem()` die Register in der Reihenfolge des PRM: FP7
    zuerst, von der höchsten Adresse abwärts (das Speicherbild ist dasselbe).
    Die Steuerregister bleiben in der festen Reihenfolge FPCR, FPSR, FPIAR.
    Hosttest `test/22_test_fpu_fmovem.c` (`make test-fpu`), mit
    Schreibprotokoll für die Reihenfolge und den Modi `(d8,An,Xn)`,
    `(xxx).W/L`, `(d16,PC)`, `(d8,PC,Xn)`, leere Liste und Steuerregister
    mit `-(An)`/`(An)+`.
