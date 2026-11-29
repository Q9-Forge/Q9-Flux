//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   q9boardrun.c                                                                      Ver. 2.30
// Owner:  AF
// Desc.:  Implementierung des Board-Boot-Runners, siehe q9boardrun.h.
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┬──────
// 26-07-05│ 1.00 │ 5.3: Erster Boot-Runner                                                 │ CF
// 26-07-05│ 1.10 │ 5.5a: cf_path-Parameter (NULL = Default BOARD_CF_IMAGE)                 │ CF
// 26-07-10│ 1.20 │ 5.7: q9_hal_con_flush() pro Runde -- TX-Ringpuffer-Rest ausliefern,     │ CF
//         │      │ auch ohne neues THRA-Byte im selben Durchlauf                           │
// 26-07-10│ 1.30 │ 5.9: Idle-Drossel -- q9_hal_sleep_ms(1) statt Busy-Loop, wenn die CPU    │ CF
//         │      │ per STOP angehalten ist UND kein IRQ ansteht (OS-9-Leerlauf)             │
// 26-07-13│ 1.40 │ 5.12: net_mode-Parameter -> q9_nic_net_mode (nat|vmnet)               │ CF
// 26-07-14│ 1.50 │ 5.17: Hauptschleifen-Poll fuer DUART/Timer genericisiert (Geraete-        │ CF
//         │      │ Registry statt hartkodierter Bloecke), QUICC bleibt bis zu seinem eigenen │
//         │      │ 5.17-Schritt explizit verdrahtet                                          │
// 26-07-14│ 1.60 │ 5.17: QUICC ebenfalls umgezogen -- Hauptschleifen-Poll ist jetzt EINE      │ CF
//         │      │ einzige Schleife ueber die Geraete-Registry, keine Sonderfaelle mehr       │
// 26-07-16│ 1.70 │ 5.19: Board-Config (cfg-Parameter) -- mehrere CF-Images (rbf/pcf) auf       │ CF
//         │      │ Onboard-CF (Master/Slave) + RC2014-SC145-Zweitinterface verteilen           │
// 26-08-03│ 1.71 │ 5.24/5.26: MC6845 (crtc) + VRAM-Geraet (fb) nach attach_nic verdrahtet    │ Ada
// 26-08-03│ 1.72 │ 5.27: Host-Video-Bridge (videobridge) initialisiert + je Hauptschleifen-    │ Ada
//         │      │ Runde gepollt                                                              │
// 26-08-07│ 1.80 │ 5.14: slirp_config/slirp_hostfwd an q9_nic_net_mode -- net_hostfwd aus    │ AF
//         │      │ der Config wird per q9_parse_hostfwd zerlegt                               │
// 26-08-13│ 1.81 │ 6.5: CPU-Zugriffe (reset/execute/set_irq/is_stopped) auf die neue           │ Cld
//         │      │ q9_cpu_backend_t-Vtable (cpu_backend.h) umgestellt, statt m68krt-Funktionen  │
//         │      │ direkt zu rufen -- Vorbereitung fuer eine zweite Zielarchitektur, reines     │
//         │      │ Refactoring (debug_state/nic_acks bleiben bewusst direkt, s. dortige       │
//         │      │ Kommentare)                                                                 │
// 26-08-14│ 1.90 │ 5.18-Fortsetzung: q9_cfg_cf_effective_base() (boardcfg.c) statt zweier hier   │ Cld
//         │      │ duplizierter Inline-Berechnungen; neue q9_board_validate_no_overlap() prueft │
//         │      │ NACH allen attach_*-Aufrufen die komplette Registry auf echte Adress-         │
//         │      │ ueberlappungen (useSlot/slot fuehrt erstmals frei waehlbare Adressen ein,     │
//         │      │ die mit fest verdrahteten Geraeten kollidieren koennten)                       │
// 26-08-15│ 2.00 │ Q9FLUX_EDITOR_de.md 4.1: neue q9_board_resolve_cpu() bildet den [board]-Key    │ Cld
//         │      │ "cpu" (boardcfg.h) auf q9_cpu_type_t ab und reicht ihn an q9_m68krt_init()      │
//         │      │ durch -- macht die CPU-Typ-Wahl config-steuerbar statt nur per versteckter      │
//         │      │ Q9_CPU=ec030-Env-Var                                                            │
// 26-11-28│ 2.10 │ YM2151-Soundchip ($FFFFB000, IRQ 1) mit Host-Tonausgabe (Q9_AUDIO=0:      │ Ada
//         │      │ stumm); IRQ je Runde = hoechstes anstehendes Level statt "letzter        │
//         │      │ Aufruf gewinnt" (i82786/YM2151 liegen unter dem Timer, s. Hauptschleife) │
// 26-11-28│ 2.20 │ VS1053b-Decoder ($FFFF5000, IRQ 1); Host-Mischer (mixer.h) fuer alle       │ Ada
//         │      │ Klangquellen, je Runde vor den Geraete-Polls; Klangregler LMC1992 an      │
//         │      │ $FFFF6000 als Nachbearbeiter und Quellenwahl des Mischers                  │
// 26-11-28│ 2.30 │ Gravis UltraSound GF1 ($FFFF7000, IRQ 1) als dritte Klangquelle;           │ Ada
//         │      │ Q9_AUDIO_WAV=<datei> schneidet die Summe als WAV mit (auch stumm)          │
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════
#include "q9boardrun.h"
#include "q9board.h"
#ifdef Q9_HAVE_CAPSTONE
#include <capstone.h>
#endif
#include "m68krt.h"
#include "q9symbol.h"
#include "q9line.h"
#include "q9gdbstub.h"
#include "../devices/duart68681/duart68681.h"      /* THRA-Mitschrift, s. dort                */
#include "../devices/nic/q9nic.h"
#include "../devices/mc6845/mc6845.h"                  /* 5.24: MC6845-CRT-Controller             */
#include "../devices/framebuf/framebuf.h"              /* 5.26: VRAM-Geraet                       */
#include "../devices/i82786/q9_i82786.h"               /* Intel A82786 Graphics Coprocessor       */
#include "../devices/audioout/mixer.h"                 /* Host-Mischer der Klangquellen           */
#include "../devices/videobridge/videobridge.h"        /* 5.27: Host-Video-Bridge                  */
#include "devreg.h"
#include "boardcfg.h"
#include "../hal/q9_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BOARD_RAM_DEFAULT (16u * 1024u * 1024u)       /* 16 MByte SIM-Bestueckung (docs/BOARD.md) */
/* 2026-09-27: RAM-Groesse aus [board] ram = <MByte> (Default 16), deshalb Variable statt Konstante;
   der Name BOARD_RAM_BYTES bleibt fuer die vielen Grenzpruefungen unten erhalten. */
static uint32_t board_ram_bytes = BOARD_RAM_DEFAULT;
#define BOARD_RAM_BYTES   board_ram_bytes
#define BOARD_ROM_MAX     (512u * 1024u)              /* 29F040-Flash: 512 KByte                  */
#define BOARD_CF_IMAGE    "local_images/board_cf.img" /* Backing-Datei, lazy angelegt (5.2c)      */
#define BOARD_SLICE_CYCLES 20000                       /* CPU-Takte je Runde zwischen Timer-Polls  */
#define Q9_MAX_HOSTFWD    8                             /* 5.14: Obergrenze net_hostfwd-Eintraege   */

/* Statisch statt Host-malloc (Q9-Grundsatz, vgl. Fixed-Heap-Entscheidung 4.9) — native-only,
   im BSS kostet das nichts, solange es unberuehrt bleibt. */
static uint8_t *board_ram;                        /* board_ram_bytes, s. o. */
static uint8_t board_rom[BOARD_ROM_MAX];
static uint8_t board_vram[Q9_FRAMEBUF_MAX_SIZE];       /* 5.26: VRAM-Backing, s. framebuf.h        */
static uint8_t board_gdp_vram[Q9_I82786_DEFAULT_VRAM_SIZE]; /* Intel A82786 VRAM (2 MB static)     */

volatile int q9_dbg_dump_requested = 0;                /* s. q9boardrun.h */
volatile int q9_dbg_resume_requested = 0;
volatile int q9_dbg_step_requested = 0;
static int q9_dbg_break_dumped = 0;                    /* genau ein Dump je Haltepunkt */

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: dbg_dump_kernel_globals
// Desc.:    Debug-Sondertaste-Handler (Ctrl-^): liest physischen RAM direkt ueber
//           q9_board_read32, ohne MMU-Uebersetzung -- genau der Speicherbereich, den ein
//           User-State-Debugger (OS-9 "debug") wegen Bus-Error nicht erreicht. Adresse 0
//           enthaelt (falls VBR=0 nach Reset gilt) den System-Global-Zeiger (Q9-OS-RE-Fund:
//           "movec VBR,A6 / movea.l (A6),A6"-Idiom); wirkt plausibel, wird automatisch auch
//           D_ExcJmp (+0x68) und die beiden Syscall-Tabellen (+0x3a4/+0x3a8) mitgedumpt.
//────────────────────────────────────────────────────────────────────────────────────────────────
#define DBG_DUMP_FILE "local_images/q9dbg_dump.txt"

/* Q9-eigener-Kernel-Zusatzdump (2026-08-31, Abschnitt "IOMan-Einbindung"/
   F$SSvc-Debugging): der ORIGINALE Microware-Kernel legt bei physisch @0
   einen ZEIGER auf den System-Global-Bereich ab (s. Kopfkommentar unten),
   unser eigener q9kernel dagegen legt Q9K_GlobBase selbst auf Adresse 0 --
   physisch @0 enthaelt dort direkt Nutzdaten, keinen Zeiger. Der
   bestehende Dump-Pfad ist deshalb fuer unseren Kernel blind (v0 liest
   dort typischerweise 0 oder ein Datenfeld, kein plausibler Zeiger --
   bricht sofort ab). Dieser Zusatzabschnitt dumpt stattdessen direkt die
   uns bekannten, festen Q9K-Adressen (Q9-OS/src/kernel/q9kernel_entry.a
   bzw. q9kernel_moddir.c): Q9K_BootList (Regionsliste, $1000) und die
   aktive Moduldirectory-Kette (Q9K_MODDIR_HEAD_ADDR, $1238) mit Name +
   Headeradresse je Eintrag -- das war der konkrete Anlass: ein
   F$Link("ioman")-Fund, der ueber diese Kette zustande kommt, aber
   weder in Q9K_BootList noch im tatsaechlich gebooteten Image ein
   echtes "ioman"-Modul hat (Verdacht: False-Positive-Treffer im
   RAM-Scan, gleiche Bug-Klasse wie der bereits am 2026-08-21 gefixte
   ROM-Remap-Fund, s. Kopfkommentar Q9K_ModDirPopulateFromBootList).
   Laeuft IMMER zusaetzlich zum bestehenden Original-Kernel-Pfad
   (unabhaengig von v0) -- bei einem tatsaechlich gebooteten
   Original-Kernel enthalten diese Adressen einfach Datenmuell, klar
   erkennbar an unplausiblen Werten. */
#define Q9K_DBG_BOOTLIST_ADDR   0x1000UL
#define Q9K_DBG_MODDIR_HEAD     0x1238UL
#define Q9K_DBG_MODDIR_NEXT_OFF 0x00UL
#define Q9K_DBG_MODDIR_HDR_OFF  0x04UL
#define Q9K_DBG_MH_NAME_OFF     0x0CUL
#define Q9K_DBG_MH_SIZE_OFF     0x04UL

#define Q9K_DBG_MODDIR_LIMIT    128u

/* Ein laufender Prozess kann seinen privaten Modulkopie-Header bereits
   benutzen, obwohl F$UnLink den Eintrag aus dem globalen Moduldirectory
   entfernt hat. In diesem Fall stammt header_hint aus A3 bzw. aus dem
   Prozessdescriptor. Die normale Headerpruefung bleibt fuer beide Wege
   identisch, damit ein beliebiger Registerwert keine falsche Zuordnung wird. */
static int dbg_module_at_header(q9_board_t *b, uint32_t hdr, uint32_t pc,
                                char *name, size_t name_len, uint32_t *base)
{
    uint32_t size, name_off;
    unsigned i;
    if (!b || !name || name_len == 0 || !base || hdr == 0 ||
        hdr >= BOARD_RAM_BYTES || BOARD_RAM_BYTES - hdr < 0x20u ||
        q9_board_read16(b, hdr) != 0x4afcu) return 0;
    name[0] = 0;
    size = q9_board_read32(b, hdr + Q9K_DBG_MH_SIZE_OFF);
    name_off = q9_board_read32(b, hdr + Q9K_DBG_MH_NAME_OFF);
    if (name_off == 0 || name_off >= size || name_off >= BOARD_RAM_BYTES - hdr)
        name_off = q9_board_read16(b, hdr + 0x0eu);
    if (size == 0 || size > BOARD_RAM_BYTES - hdr || name_off == 0 ||
        name_off >= size || name_off >= BOARD_RAM_BYTES - hdr ||
        pc < hdr || pc - hdr >= size) return 0;
    for (i = 0; i + 1u < name_len && name_off + i < size; i++) {
        uint8_t c = q9_board_read8(b, hdr + name_off + i);
        if (c & 0x80u) c &= 0x7fu;
        if (c == 0 || c < 0x20u || c > 0x7eu) break;
        name[i] = (char)c;
    }
    name[i] = 0;
    if (!name[0]) return 0;
    *base = hdr;
    return 1;
}

/* Symbolisiert zuerst ein gueltiges Prozessmodul (falls mitgegeben), danach
   die global verlinkten Module und zuletzt den festen Kernel. */
static int dbg_module_at_pc(q9_board_t *b, uint32_t pc, uint32_t header_hint,
                            char *name, size_t name_len, uint32_t *base)
{
    uint32_t slot;
    unsigned guard = 0;
    if (!b || !name || name_len == 0 || !base) return 0;
    name[0] = 0;
    if (header_hint && dbg_module_at_header(b, header_hint, pc, name, name_len, base))
        return 1;
    slot = q9_board_read32(b, Q9K_DBG_MODDIR_HEAD);
    while (slot != 0 && slot < BOARD_RAM_BYTES && guard++ < Q9K_DBG_MODDIR_LIMIT) {
        uint32_t hdr = q9_board_read32(b, slot + Q9K_DBG_MODDIR_HDR_OFF);
        if (dbg_module_at_header(b, hdr, pc, name, name_len, base)) return 1;
        slot = q9_board_read32(b, slot + Q9K_DBG_MODDIR_NEXT_OFF);
    }
    return 0;
}

static int dbg_symbolize_pc_hint(q9_board_t *b, uint32_t pc, uint32_t header_hint,
                                 char *out, size_t out_len)
{
    char module[33];
    uint32_t base, size, module_crc = 0;
    if (!out || out_len == 0) return 0;
    out[0] = 0;
    if (dbg_module_at_pc(b, pc, header_hint, module, sizeof(module), &base)) {
        size = q9_board_read32(b, base + Q9K_DBG_MH_SIZE_OFF);
        if (size >= 3u && size <= BOARD_RAM_BYTES - base) {
            module_crc = ((uint32_t)q9_board_read8(b, base + size - 3u) << 16) |
                         ((uint32_t)q9_board_read8(b, base + size - 2u) << 8) |
                         (uint32_t)q9_board_read8(b, base + size - 1u);
        }
        if (!q9_symbolize_module_pc(module, base, pc, module_crc, out, out_len))
            snprintf(out, out_len, "%s+0x%x", module, (unsigned)(pc - base));
        return 1;
    }
    return q9_symbolize_pc(pc, out, out_len);
}

static int dbg_lookup_line_hint(q9_board_t *b, uint32_t pc, uint32_t header_hint,
                                char *out, size_t out_len)
{
    char module[33];
    uint32_t base;
    if (dbg_module_at_pc(b, pc, header_hint, module, sizeof(module), &base))
        return q9_line_lookup_module(module, base, pc, out, out_len);
    return q9_line_lookup(pc, out, out_len);
}

static void dbg_dump_q9kernel_extras(q9_board_t *b, FILE *f)
{
    fprintf(f, "\n--- Q9-eigener-Kernel-Zusatzdump ---\n");
    fprintf(f, "Q9K_BootList @0x%04lx (Regionen Basis/Laenge, bis Basis=0):\n",
            (unsigned long)Q9K_DBG_BOOTLIST_ADDR);
    for (int i = 0; i < 64; i++) {
        uint32_t entryAddr = (uint32_t)Q9K_DBG_BOOTLIST_ADDR + (uint32_t)(i * 8);
        uint32_t base = q9_board_read32(b, entryAddr);
        if (base == 0)
            break;
        uint32_t len = q9_board_read32(b, entryAddr + 4);
        fprintf(f, "  [%2d] Basis=%08x Laenge=%08x (Ende=%08x)\n", i, base, len, base + len);
    }

    fprintf(f, "Moduldirectory-Kette ab Q9K_MODDIR_HEAD_ADDR @0x%04lx:\n",
            (unsigned long)Q9K_DBG_MODDIR_HEAD);
    uint32_t slot = q9_board_read32(b, Q9K_DBG_MODDIR_HEAD);
    int      guard = 0;
    if (slot == 0)
        fprintf(f, "  (leer)\n");
    while (slot != 0 && slot < BOARD_RAM_BYTES && guard < 64) {
        uint32_t hdrAddr = q9_board_read32(b, slot + Q9K_DBG_MODDIR_HDR_OFF);
        char     name[33];
        int      k;

        for (k = 0; k < 32; k++) {
            uint8_t c;
            if (hdrAddr == 0 || hdrAddr >= BOARD_RAM_BYTES) { name[k] = 0; break; }
            uint32_t nameOff = q9_board_read32(b, hdrAddr + Q9K_DBG_MH_NAME_OFF);
            c = q9_board_read8(b, hdrAddr + nameOff + (uint32_t)k);
            if (c == 0) { name[k] = 0; break; }
            name[k] = (char)c;
        }
        name[32] = 0;

        uint32_t modSize = (hdrAddr != 0 && hdrAddr < BOARD_RAM_BYTES)
                                ? q9_board_read32(b, hdrAddr + Q9K_DBG_MH_SIZE_OFF)
                                : 0;
        /* TyLang direkt aus dem MODDIR-Slot (nicht aus dem Modulheader selbst --
           genau der Wert, den Q9K_ModDirLinkByName fuer den Typ-Filter-Vergleich
           heranzieht, s. q9kernel_moddir.c Q9K_MODDIR_TYLANG_OFF=0x08). */
        uint16_t tyLang;
        {
            uint8_t hi = q9_board_read8(b, slot + 0x08UL);
            uint8_t lo = q9_board_read8(b, slot + 0x09UL);
            tyLang = (uint16_t)((hi << 8) | lo);
        }

        fprintf(f, "  Slot=%08x HdrPtr=%08x Groesse=%08x TyLang=%04x Name=\"%s\"\n",
                slot, hdrAddr, modSize, tyLang, name);
        slot = q9_board_read32(b, slot + Q9K_DBG_MODDIR_NEXT_OFF);
        guard++;
    }
    if (guard >= 64)
        fprintf(f, "  (Abbruch nach 64 Eintraegen -- moegliche Ringkette?)\n");

    {   /* Warteschlangen des eigenen Kernels durchlaufen. Die Sentinels und
           Feldoffsets stammen aus q9kernel_sched.c (Ready $1240, Wait $12A0,
           Sleep $12F0; next=+$30, prev=+$34, Zustand=+$1d, ID=+$26-2).
           Zweck: sehen, in WELCHER Schlange ein Prozess wirklich haengt --
           der Zustandsbuchstabe allein sagt das nicht. */
        static const uint32_t sent[3] = { 0x1240u, 0x12A0u, 0x12F0u };
        static const char    *snam[3] = { "Ready", "Wait", "Sleep" };
        uint32_t q;

        for (q = 0u; q < 3u; q++) {
            uint32_t node = q9_board_read32(b, sent[q] + 0x30u);
            uint32_t guard = 0u;

            fprintf(f, "%s-Queue @%04x:", snam[q], (unsigned)sent[q]);
            while (node != sent[q] && guard++ < 16u) {
                if (node == 0u || node >= 0x1000000u) {
                    fprintf(f, " <unplausibel %08x>", (unsigned)node);
                    break;
                }
                fprintf(f, " %08x(P$State=%04x '%c' P$Signal=%04x)", (unsigned)node,
                        (unsigned)q9_board_read16(b, node + 0x1cu),
                        (int)q9_board_read8(b, node + 0x1du),
                        (unsigned)q9_board_read16(b, node + 0x26u));
                node = q9_board_read32(b, node + 0x30u);
            }
            if (guard == 0u) {
                fprintf(f, " (leer)");
            }
            fprintf(f, "\n");
        }
    }

    {   /* Mitschrift der F$SSvc-Registrierungen (Q9-OS q9kernel_ssvc.c legt
           sie ab $1700 ab: [0] Anzahl, dann je 12 Byte Code/Routine/
           Tabelleneintrag). Zeigt, WER welchen Slot zuletzt beschreibt. */
        uint32_t n = q9_board_read32(b, 0x1700u);
        uint32_t k;

        fprintf(f, "F$SSvc-Registrierungen: %u\n", (unsigned)n);
        if (n > 40u) { n = 40u; }
        for (k = 0; k < n; k++) {
            uint32_t rec = 0x1704u + k * 12u;
            unsigned code = (unsigned)q9_board_read32(b, rec);
            fprintf(f, "    [%2u] Code $%04x -> %08x   (Eintrag @%08x)\n",
                    (unsigned)k, code,
                    (unsigned)q9_board_read32(b, rec + 4u),
                    (unsigned)q9_board_read32(b, rec + 8u));
        }
    }

    {   /* Wohin zeigen die I$-Slots wirklich? Verlaesslich: die Dispatch-Tabellen stehen in
           D_SysDis ($3a4) / D_UsrDis ($3a8), der Eintrag eines Dienstes bei
           Basis + Callcode*4. */
        uint32_t sysdis = q9_board_read32(b, 0x3a4u);
        uint32_t usrdis = q9_board_read32(b, 0x3a8u);
        static const unsigned codes[] = { 0x00u, 0x01u, 0x03u, 0x0au, 0x28u, 0x2eu, 0x31u, 0x38u, 0x5cu, 0x64u, 0x82u, 0x84u, 0x86u, 0x89u, 0x8cu, 0x8fu };
        unsigned k;

        fprintf(f, "I$-Dispatch-Slots (SysDis @%08x / UsrDis @%08x):\n",
                (unsigned)sysdis, (unsigned)usrdis);
        for (k = 0; k < sizeof codes / sizeof codes[0]; k++) {
            fprintf(f, "    $%02x: sys=%08x  usr=%08x\n", codes[k],
                    (unsigned)q9_board_read32(b, sysdis + codes[k] * 4u),
                    (unsigned)q9_board_read32(b, usrdis + codes[k] * 4u));
        }
        fprintf(f, "F$SSvc extern markers: $82=%02x $84=%02x $8f=%02x\n",
                (unsigned)q9_board_read8(b, 0x1482u),
                (unsigned)q9_board_read8(b, 0x1484u),
                (unsigned)q9_board_read8(b, 0x148fu));
    }

    {   /* FLink-Eingabe direkt aus dem Q9-OS-Trace: $15414c ist der
           zuletzt beobachtete Namezeiger. Die fruehere Anzeige ab $1710
           war falsch, weil dieser Bereich zur Memory-Owner-Tabelle gehoert. */
        uint32_t namePtr = q9_board_read32(b, 0x15414cu);
        uint32_t filt = q9_board_read32(b, 0x154144u);
        char nm[13];
        unsigned k;
        for (k = 0; k < 12u; k++) {
            unsigned ch = (namePtr < BOARD_RAM_BYTES)
                        ? q9_board_read8(b, namePtr + k) : 0;
            nm[k] = (ch >= 0x20u && ch < 0x7fu) ? (char)ch : (ch ? '?' : '\0');
            if (!ch) { break; }
        }
        nm[12] = '\0';
        uint32_t inputNamePtr = q9_board_read32(b, 0x154158u);
        char inputNm[64];
        memset(inputNm, 0, sizeof(inputNm));
        for (size_t k = 0; k + 1 < sizeof(inputNm); ++k) {
            unsigned char ch = (inputNamePtr < BOARD_RAM_BYTES) ? q9_board_read8(b, inputNamePtr + k) : 0;
            inputNm[k] = (char)ch;
            if (ch == 0 || (ch & 0x80u)) {
                inputNm[k] = (char)(ch & 0x7fu);
                break;
            }
        }
        fprintf(f, "Letzte Modulsuche: Filter=%04x Name=\"%s\" InputA0=%08x InputName=\"%s\"\n",
                (unsigned)filt, nm, (unsigned)inputNamePtr, inputNm);
        fprintf(f, "FModul-Scratch: ty=%08x name=%08x outty=%08x outar=%08x entry=%08x err=%08x ok=%08x\n",
                (unsigned)q9_board_read32(b, 0x1a00u),
                (unsigned)q9_board_read32(b, 0x1a04u),
                (unsigned)q9_board_read32(b, 0x1a08u),
                (unsigned)q9_board_read32(b, 0x1a0cu),
                (unsigned)q9_board_read32(b, 0x1a10u),
                (unsigned)q9_board_read32(b, 0x1a14u),
                (unsigned)q9_board_read32(b, 0x1a18u));
        fprintf(f, "FModul-C-Trace: ty=%08x name=%08x slot=%08x err=%08x ok=%08x\n",
                (unsigned)q9_board_read32(b, 0x15415cu),
                (unsigned)q9_board_read32(b, 0x154160u),
                (unsigned)q9_board_read32(b, 0x154164u),
                (unsigned)q9_board_read32(b, 0x154168u),
                (unsigned)q9_board_read32(b, 0x15416cu));
        fprintf(f, "FLink-C-Bridge: ty=%08x name=%08x slot=%08x\n",
                (unsigned)q9_board_read32(b, 0x154170u),
                (unsigned)q9_board_read32(b, 0x154174u),
                (unsigned)q9_board_read32(b, 0x154178u));
        fprintf(f, "FLink-A0-before-C: %08x\n",
                (unsigned)q9_board_read32(b, 0x15417cu));
        fprintf(f, "FLink-C-entry: %08x\n",
                (unsigned)q9_board_read32(b, 0x1f70u));
        fprintf(f, "FLink-search-diag: iter=%08x slot=%08x header=%08x guard=%08x\n",
                (unsigned)q9_board_read32(b, 0x154180u),
                (unsigned)q9_board_read32(b, 0x154184u),
                (unsigned)q9_board_read32(b, 0x154188u),
                (unsigned)q9_board_read32(b, 0x15418cu));
    }

    {   /* F$Link-Diagnose des eigenen Kernels: der Status bleibt auch bei
           einem wiederholten externen IOMan-Aufruf erhalten. */
        fprintf(f, "F$Link-Trace: status=%08x d0=%08x d1=%08x a0=%08x a1=%08x a2=%08x frame=%08x\n",
                (unsigned)q9_board_read32(b, 0x154140u),
                (unsigned)q9_board_read32(b, 0x154144u),
                (unsigned)q9_board_read32(b, 0x154148u),
                (unsigned)q9_board_read32(b, 0x15414cu),
                (unsigned)q9_board_read32(b, 0x154150u),
                (unsigned)q9_board_read32(b, 0x154154u),
                (unsigned)q9_board_read32(b, 0x13c4u));
        fprintf(f, "FLink-frame: mode=%08x entry-sp=%08x entry-word=%08x entry-pc=%08x post-sp=%08x post0=%08x post4=%08x post-pc=%08x rte-pc=%08x rte-sr=%08x\n",
                (unsigned)q9_board_read32(b, 0x154194u),
                (unsigned)q9_board_read32(b, 0x154198u),
                (unsigned)q9_board_read32(b, 0x15419cu),
                (unsigned)q9_board_read32(b, 0x1541acu),
                (unsigned)q9_board_read32(b, 0x1541a0u),
                (unsigned)q9_board_read32(b, 0x1541a4u),
                (unsigned)q9_board_read32(b, 0x1541a8u),
                (unsigned)q9_board_read32(b, 0x1541b0u),
                (unsigned)q9_board_read32(b, 0x1541b4u),
                (unsigned)q9_board_read32(b, 0x1541b8u));
    }

    {   /* F$Fork scratch fields: distinguish a failed lookup/allocation from
           a child that was created but never reached its entry point. */
        uint32_t name_ptr = q9_board_read32(b, 0x128cu);
        uint32_t flink_a0 = q9_board_read32(b, 0x15414cu);
        char name_str[32] = "";
        char flink_str[32] = "";
        if (name_ptr && name_ptr < 0x1000000u) {
            uint32_t ni;
            for (ni = 0; ni < 31u; ni++) {
                uint8_t c = q9_board_read8(b, name_ptr + ni);
                if (c < 0x20u || c > 0x7eu) break;
                name_str[ni] = (char)c; name_str[ni+1] = 0;
            }
        }
        if (flink_a0 && flink_a0 < 0x1000000u) {
            uint32_t ni;
            for (ni = 0; ni < 31u; ni++) {
                uint8_t c = q9_board_read8(b, flink_a0 + ni);
                if (c < 0x20u || c > 0x7eu) break;
                flink_str[ni] = (char)c; flink_str[ni+1] = 0;
            }
        }
        fprintf(f, "F$Fork-Trace: type=%08x addmem=%08x params=%08x paths=%08x prio=%08x name=%08x (\"%s\") param=%08x child=%08x error=%08x success=%08x\n",
                (unsigned)q9_board_read32(b, 0x1278u),
                (unsigned)q9_board_read32(b, 0x127cu),
                (unsigned)q9_board_read32(b, 0x1280u),
                (unsigned)q9_board_read32(b, 0x1284u),
                (unsigned)q9_board_read32(b, 0x1288u),
                (unsigned)name_ptr,
                name_str,
                (unsigned)q9_board_read32(b, 0x1290u),
                (unsigned)q9_board_read32(b, 0x1294u),
                (unsigned)q9_board_read32(b, 0x1298u),
                (unsigned)q9_board_read32(b, 0x129cu));
        fprintf(f, "F$Link-Name:  a0=%08x (\"%s\")\n", (unsigned)flink_a0, flink_str);
        if (flink_a0 >= 16u) {
            uint32_t base = flink_a0 - 16u;
            uint32_t di;
            fprintf(f, "  Mem around F$Link a0 (%08x):\n   ", (unsigned)base);
            for (di = 0; di < 32u; di++) fprintf(f, " %02x", q9_board_read8(b, base + di));
            fputc('\n', f);
        }
        if (name_ptr >= 16u) {
            uint32_t base = name_ptr - 16u;
            uint32_t di;
            fprintf(f, "  Mem around F$Fork a0 (%08x):\n   ", (unsigned)base);
            for (di = 0; di < 32u; di++) fprintf(f, " %02x", q9_board_read8(b, base + di));
            fputc('\n', f);
        }
    }

    {   /* F$Chain scratch: zeigt den Aufbau des neuen Prozessblocks und die
           fuer die spaetere Freigabe markierten alten Chain-Daten. */
        fprintf(f, "F$Chain-Trace: type=%08x addmem=%08x params=%08x paths=%08x prio=%08x name=%08x param=%08x error=%08x ok=%08x oldblock=%08x oldsize=%08x oldmod=%08x\n",
                (unsigned)q9_board_read32(b, 0x1ba0u),
                (unsigned)q9_board_read32(b, 0x1ba4u),
                (unsigned)q9_board_read32(b, 0x1ba8u),
                (unsigned)q9_board_read32(b, 0x1bacu),
                (unsigned)q9_board_read32(b, 0x1bb0u),
                (unsigned)q9_board_read32(b, 0x1bb4u),
                (unsigned)q9_board_read32(b, 0x1bb8u),
                (unsigned)q9_board_read32(b, 0x1bbcu),
                (unsigned)q9_board_read32(b, 0x1bc0u),
                (unsigned)q9_board_read32(b, 0x1bc4u),
                (unsigned)q9_board_read32(b, 0x1bc8u),
                (unsigned)q9_board_read32(b, 0x1bccu));
        fprintf(f, "I$ChgDir-Diagnose: %08x\n",
                (unsigned)q9_board_read32(b, 0x154190u));
    }

    {   /* Prozessliste (Q9-Kernel, 2026-10-06): alle belegten Deskriptoren des
           Pools ($1204 Basis, $1220 Anzahl, Slot $400). Zeigt Zustand, Signal,
           gesicherten PC (Rahmen bei SavedSP: 60 Byte Register, SR, PC),
           Primaermodul und I/O-Warteschlangenfelder -- um "verschwundene"
           Prozesse zu finden, die in keiner Queue stehen. */
        uint32_t pbase = q9_board_read32(b, 0x1204u);
        uint32_t pcnt  = q9_board_read32(b, 0x1220u);
        uint32_t pid;
        if (pbase && pcnt && pcnt <= 256u) {
            fprintf(f, "Prozessliste (Pool %08x, %u Slots):\n", (unsigned)pbase, (unsigned)pcnt);
            for (pid = 1; pid <= pcnt; pid++) {
                uint32_t d = pbase + (pid - 1u) * 0x400u;
                uint32_t ssp = q9_board_read32(b, d + 0x08u);
                uint32_t mh = q9_board_read32(b, d + 0x38u);
                char nm[16] = "";
                if (q9_board_read16(b, d + 0x00u) != pid) continue; /* frei: Freilisten-Zeiger bei +0 */
                if (mh && mh < 0x1000000u) {
                    uint32_t no = q9_board_read32(b, mh + 0x0cu), k;
                    for (k = 0; k < 15u; k++) {
                        uint8_t ch = q9_board_read8(b, mh + no + k);
                        if (ch < 0x20u || ch > 0x7eu) break;
                        nm[k] = (char)ch; nm[k + 1] = 0;
                    }
                }
                {
                    char sym[96] = "";
                    char line[160] = "";
                    uint32_t saved_pc = ssp && ssp < 0x1000000u ? q9_board_read32(b, ssp + 62u) : 0u;
                    (void)dbg_symbolize_pc_hint(b, saved_pc, mh, sym, sizeof(sym));
                    (void)dbg_lookup_line_hint(b, saved_pc, mh, line, sizeof(line));
                    fprintf(f, "  pid=%2u desc=%08x id=%04x state=%04x sig=%04x ssp=%08x pc=%08x%s%s%s%s%s%s mod=%-10s ioq=%04x/%04x nest=%08x rtrap=%04x path=%04x %04x %04x %04x\n",
                        (unsigned)pid, (unsigned)d, (unsigned)q9_board_read16(b, d),
                        (unsigned)q9_board_read16(b, d + 0x1cu), (unsigned)q9_board_read16(b, d + 0x26u),
                        (unsigned)ssp, (unsigned)saved_pc, sym[0] ? " (" : "", sym[0] ? sym : "", sym[0] ? ")" : "",
                        line[0] ? " [" : "", line[0] ? line : "", line[0] ? "]" : "", nm,
                        (unsigned)q9_board_read16(b, d + 0x2d4u), (unsigned)q9_board_read16(b, d + 0x2d6u),
                        (unsigned)q9_board_read32(b, d + 0x3acu), (unsigned)q9_board_read16(b, d + 0x3f8u),
                        (unsigned)q9_board_read16(b, d + 0x168u), (unsigned)q9_board_read16(b, d + 0x16au),
                        (unsigned)q9_board_read16(b, d + 0x16cu), (unsigned)q9_board_read16(b, d + 0x16eu));
                }
            }
        }
    }

    {   /* Syscall-Trace-Ringpuffer des Developer-Kernels (Q9-OS Fortsetzung 119):
           Buchfuehrung ab $2000 (Adresse, Groesse, Schreib-/Leseoffset,
           belegt, geschrieben, verloren). Roh ausgegeben, damit ein Host-
           Dekoder (Q9-OS tools/q9trace_decode.py) die letzten Saetze lesen
           kann -- auch nach einem Haenger, wenn kein OS-9-Programm mehr laeuft. */
        uint32_t ta = q9_board_read32(b, 0x2000u), ts = q9_board_read32(b, 0x2004u);
        if (ta && ts && ts <= 0x100000u && ta < 0x1000000u) {
            uint32_t k;
            fprintf(f, "\n--- Q9-Trace-Puffer addr=%08x size=%08x wr=%08x rd=%08x used=%08x written=%08x lost=%08x enabled=%08x ---\n",
                    (unsigned)ta, (unsigned)ts, (unsigned)q9_board_read32(b, 0x2008u), (unsigned)q9_board_read32(b, 0x200Cu),
                    (unsigned)q9_board_read32(b, 0x2010u), (unsigned)q9_board_read32(b, 0x2014u),
                    (unsigned)q9_board_read32(b, 0x2018u), (unsigned)q9_board_read32(b, 0x2020u));
            for (k = 0; k < ts; k += 32u) {
                uint32_t j;
                fprintf(f, "T %06x ", (unsigned)k);
                for (j = 0; j < 32u && k + j < ts; j++)
                    fprintf(f, "%02x", (unsigned)q9_board_read8(b, ta + k + j));
                fputc('\n', f);
            }
            fprintf(f, "--- Ende Q9-Trace-Puffer ---\n");
        }
    }

    {   /* Laufender Prozess: P$State ist im echten Layout ein WORT bei +$1c
           (REF/OS9/SRC/DEFS/process.a). sc68681 prueft nach dem Aufwachen
           dessen Bit 1 im OBEREN Byte und bricht dann ab. */
        uint32_t cur = q9_board_read32(b, 0x4cu);
        fprintf(f, "D_Proc=%08x  P$State=%04x  P$Signal=%04x\n",
                (unsigned)cur,
                cur ? (unsigned)q9_board_read16(b, cur + 0x1cu) : 0u,
                cur ? (unsigned)q9_board_read16(b, cur + 0x26u) : 0u);
        if (cur) {
            fprintf(f, "  allocbase=%08x allocsize=%08x a6=%08x\n",
                    (unsigned)q9_board_read32(b, cur + 0x1b0u),
                    (unsigned)q9_board_read32(b, cur + 0x1b4u),
                    (unsigned)(q9_board_read32(b, cur + 0x1b0u) + 0x8000u));
            {
                uint32_t savedsp = q9_board_read32(b, cur + 0x08u);
                fprintf(f, "  savedsp=%08x entrypc=%08x frame:",
                        (unsigned)savedsp,
                        (unsigned)q9_board_read32(b, cur + 0x1c8u));
                if (savedsp < BOARD_RAM_BYTES && savedsp + 68u <= BOARD_RAM_BYTES) {
                    fprintf(f, " d0=%08x a6=%08x sr=%04x pc=%08x fmt=%04x",
                            (unsigned)q9_board_read32(b, savedsp),
                            (unsigned)q9_board_read32(b, savedsp + 0x38u),
                            (unsigned)q9_board_read16(b, savedsp + 0x3cu),
                            (unsigned)q9_board_read32(b, savedsp + 0x3eu),
                            (unsigned)q9_board_read16(b, savedsp + 0x42u));
                } else {
                    fputs(" <unplausibel>", f);
                }
                fputc('\n', f);
            }
            unsigned path;
            fprintf(f, "  P$Path:");
            for (path = 0; path < 8u; path++) {
                fprintf(f, " %u=%04x", path,
                        (unsigned)q9_board_read16(b, cur + 0x168u + path * 2u));
            }
            fprintf(f, "\n");
        }
    }

    {   /* Statischer Speicher des Konsolentreibers (V_STAT aus dem ersten
           Geraetetabelleneintrag). sc68681 haelt dort u.a. seinen
           Eingabe-Ringpuffer und die Flusskontroll-Flags -- ohne Blick
           darauf ist jede Aussage ueber "Puffer leer" Spekulation. */
        uint32_t devtbl = q9_board_read32(b, 0x80u);
        uint32_t vstat  = devtbl ? q9_board_read32(b, devtbl + 4u) : 0u;
        uint32_t r;

        fprintf(f, "Treiber-Statik V_STAT=%08x:\n", (unsigned)vstat);
        if (vstat) {
            for (r = 0; r < 0x140u; r += 16u) {
                unsigned c;
                fprintf(f, "  +%02x:", (unsigned)r);
                for (c = 0; c < 16u; c++) {
                    fprintf(f, " %02x", (unsigned)q9_board_read8(b, vstat + r + c));
                }
                fputc('\n', f);
            }
        }
    }

    {   /* Welcher Callcode landete zuletzt im Unimplemented-Stub, und wie oft
           kam das vor? (Q9-OS legt beides ab $1730 ab, wenn die Diagnose
           dort eingeschaltet ist.) Dazu der aktuelle Inhalt der
           Callcode-Zelle $1370, die der Dispatcher beim Eintritt fuellt. */
        fprintf(f, "Unimplemented: letzter Callcode=$%02x  Anzahl=%u   ($1370 jetzt=$%02x)\n",
                (unsigned)q9_board_read16(b, 0x1730u),
                (unsigned)q9_board_read16(b, 0x1732u),
                (unsigned)q9_board_read16(b, 0x1370u));
    }

    {   /* Pfad-Deskriptor-Blocktabelle (D_PthDBT, $48) mit dem Lock-Feld
           jedes Deskriptors. IOMans File-Manager-Wrapper (ioman+$14f8)
           sperrt den Pfad ueber +$8 und gibt ihn nur frei, wenn der Wert
           beim Rueckweg noch derselbe ist -- bleibt er stehen, scheitert
           jeder weitere Open. */
        uint32_t dbt = q9_board_read32(b, 0x48u);
        unsigned k;

        fprintf(f, "Pfad-Pool-Basis ($1214)=%08x  erster Deskriptor-Lock(+$8)=%04x\n",
                (unsigned)q9_board_read32(b, 0x1214u),
                (unsigned)q9_board_read16(b, q9_board_read32(b, 0x1214u) + 8u));
        fprintf(f, "D_PthDBT=%08x  Hoechstindex=%u\n", (unsigned)dbt,
                dbt ? (unsigned)q9_board_read16(b, dbt) : 0u);
        if (dbt) {
            for (k = 1; k <= 4u; k++) {
                uint32_t pd = q9_board_read32(b, dbt + k * 4u);
                if (!pd) { continue; }
                fprintf(f, "  Pfad %u: PD=%08x  PD_PD=%04x PD_MOD=%02x  LOCK(+$8)=%04x\n",
                        k, (unsigned)pd,
                        (unsigned)q9_board_read16(b, pd),
                        (unsigned)q9_board_read8(b, pd + 2u),
                        (unsigned)q9_board_read16(b, pd + 8u));
            }
        }
    }

    {   /* Frei waehlbare PC-Zaehler (Q9_COUNT_PC), s. m68krt.c */
        uint32_t k;
        if (q9_dbg_cpc_n > 0u) {
            fputs("PC-Zaehler (Q9_COUNT_PC):", f);
            for (k = 0u; k < q9_dbg_cpc_n; k++) {
                fprintf(f, " %08x=%u", (unsigned)q9_dbg_cpc_addr[k],
                        (unsigned)q9_dbg_cpc_hits[k]);
            }
            fputc('\n', f);
        }
    }

    {   /* Diagnose-Scratchzellen des eigenen Kernels ($1600-$1620) -- die
           Syscall-Bruecken legen dort Ein-/Ausgabewerte ab (s.
           Q9K_SEND_SCRATCH_* in q9kernel_procsleep.c). */
        uint32_t z;
        fprintf(f, "Scratchzellen $1600-$1620:");
        for (z = 0x1600u; z <= 0x1620u; z += 4u) {
            fprintf(f, " %08x", (unsigned)q9_board_read32(b, z));
        }
        fprintf(f, "\n");
    }

    {   /* F$VModul bridge state ($162c-$163c). These fields preserve the
           last module header, size, directory result, error, and success
           flag without adding console traffic to the guest. */
        fprintf(f,
                "F$VModul-Trace: hdr=%08x size=%08x entry=%08x "
                "error=%08x success=%08x\n",
                (unsigned)q9_board_read32(b, 0x162cu),
                (unsigned)q9_board_read32(b, 0x1630u),
                (unsigned)q9_board_read32(b, 0x1634u),
                (unsigned)q9_board_read32(b, 0x1638u),
                (unsigned)q9_board_read32(b, 0x163cu));
    }

    {   /* F$TLink/M$Init-Registerspur aus q9kernel_entry.a. Diese Felder
           werden nur vom aktuellen TLink-Aufruf beschrieben und erlauben
           den Vergleich von A3 (C-Runtime-Sentinel) vor/nach M$Init, ohne
           den Gast in einem heissen Pfad mit Konsolenausgabe zu stoeren. */
        fprintf(f,
                "F$TLink-Trace: proc=%08x entry(A3=%08x A6=%08x) "
                "mod=%08x init=%08x exec=%08x stat=%08x "
                "err=%08x ok=%08x "
                "pre-init(A3=%08x A6=%08x) post-init(A3=%08x A6=%08x)\n",
                (unsigned)q9_board_read32(b, 0x154100u),
                (unsigned)q9_board_read32(b, 0x154104u),
                (unsigned)q9_board_read32(b, 0x154108u),
                (unsigned)q9_board_read32(b, 0x15411cu),
                (unsigned)q9_board_read32(b, 0x154120u),
                (unsigned)q9_board_read32(b, 0x154124u),
                (unsigned)q9_board_read32(b, 0x154128u),
                (unsigned)q9_board_read32(b, 0x15412cu),
                (unsigned)q9_board_read32(b, 0x154130u),
                (unsigned)q9_board_read32(b, 0x15410cu),
                (unsigned)q9_board_read32(b, 0x154110u),
                (unsigned)q9_board_read32(b, 0x154114u),
                (unsigned)q9_board_read32(b, 0x154118u));
    }

    {   /* Schreib-Watch (s. m68krt.c). Steht bewusst hier oben: der spaetere
           Zeigerlauf bricht ab, sobald ein Wert unplausibel ist -- alles
           dahinter wurde nie ausgegeben und der Watch sah leer aus, obwohl
           er Treffer hatte. */
        uint32_t z, first, cnt;
        fprintf(f, "\n--- Schreibzugriffe im Watch-Fenster (Q9_WATCH_ADDR/_LEN): %u, Zaehlerstand jetzt #%u ---\n",
                (unsigned)q9_dbg_wv_n, (unsigned)q9_dbg_write_seq_now());
        cnt   = (q9_dbg_wv_n < Q9_DBG_WV_SIZE) ? q9_dbg_wv_n : Q9_DBG_WV_SIZE;
        first = q9_dbg_wv_n - cnt;   /* aeltester noch vorhandener Treffer */
        for (z = first; z < q9_dbg_wv_n; z++) {
            uint32_t i = z % Q9_DBG_WV_SIZE;
            fprintf(f, "    #%-10u pc=%08x -> %08x schrieb %08x (%u Byte)\n",
                    (unsigned)q9_dbg_wv_seq[i],
                    (unsigned)q9_dbg_wv_pc[i], (unsigned)q9_dbg_wv_adr[i],
                    (unsigned)q9_dbg_wv_val[i], (unsigned)q9_dbg_wv_size[i]);
        }
    }

    {   /* Q9K_RaceRing (TEMPORAER, 2026-09-11, zehnte Arbeitssitzung, s.
           q9kernel_entry.a Kopfkommentar bei Q9K_RaceRingBase): 8192 Slots
           a 8 Byte (Marker.l/PC.l) ab $1440C0, laufender Schreibindex bei
           $1540C0 (kein Modulo beim Schreiben -- hier beim Lesen maskiert).
           Marker: Vektornummer (Timer=30, DUART meist 27) fuer einen
           Interrupt-Eintritt, $58='X' fuer den Anfang von
           Q9K_TrapCallExternal, $41='A' fuer den PC unmittelbar vor dem
           abschliessenden RTE in Q9K_TrapAfterCall. Gesucht: ein Interrupt-
           Eintrag zeitlich zwischen einem 'X' und dem zugehoerigen 'A'.
           Ausgabe gefiltert: nur X/A-Marker plus je 3 Nachbareintraege --
           bei 8192 Slots waeren alle Timer-Ticks sonst unlesbar viel Text. */
        uint32_t idx = q9_board_read32(b, 0x1540C0u);
        uint32_t cnt = (idx < 8192u) ? idx : 8192u;
        uint32_t first = idx - cnt;
        uint32_t z;
        uint32_t shown_until = 0;  /* zuletzt gedruckter Index + 1, verhindert Dopplung */

        fprintf(f, "\n--- Q9K_RaceRing (Index=%u, %u Eintraege im Puffer, gefiltert: X/A +/-3) ---\n",
                (unsigned)idx, (unsigned)cnt);
        for (z = first; z < idx; z++) {
            uint32_t slot = z & 0x1FFFu;
            uint32_t addr = 0x1440C0u + slot * 8u;
            uint32_t marker = q9_board_read32(b, addr);

            if (marker == 0x58u || marker == 0x41u ||
                (marker >= 0x5400u && marker <= 0x54FFu) ||
                /* 2026-10-02, Fortsetzung 101: zeigt auch einen
                   Q9K_TimerIRQHandler-Rahmenvalidierungs-Treffer (Marker
                   30 mit einem implausibel grossen PC-Wert aus dem
                   faulen Rahmen) -- bleibt sonst wie jeder gewoehnliche
                   Timer-Tick ohne X/A-Naehe unsichtbar gefiltert. */
                (marker == 30u && q9_board_read32(b, addr + 4u) > 0x01000000u)) {
                uint32_t s = (z >= first + 3u) ? z - 3u : first;
                uint32_t e = (z + 4u < idx) ? z + 4u : idx;
                uint32_t w;

                if (s < shown_until) s = shown_until;
                for (w = s; w < e; w++) {
                    uint32_t wslot = w & 0x1FFFu;
                    uint32_t waddr = 0x1440C0u + wslot * 8u;
                    uint32_t wmarker = q9_board_read32(b, waddr);
                    uint32_t wpc     = q9_board_read32(b, waddr + 4u);
                    char tagbuf[48];
                    const char *tag = tagbuf;

                    tagbuf[0] = 0;
                    if (wmarker == 0x58u) tag = " (X=Anfang extern)";
                    else if (wmarker == 0x41u) tag = " (A=vor RTE)";
                    else if (wmarker == 30u) tag = " (Timer-IRQ)";
                    else if (wmarker >= 0x5400u && wmarker <= 0x54FFu)
                        snprintf(tagbuf, sizeof tagbuf, " (T=TrapDispatch-Start, Funktionscode=$%02x)",
                                 (unsigned)(wmarker - 0x5400u));
                    else if (wmarker < 30u) tag = " (IRQ-Vektor)";
                    fprintf(f, "    #%-6u marker=%5u ($%04x) pc=%08x%s\n",
                            (unsigned)w, (unsigned)wmarker, (unsigned)wmarker,
                            (unsigned)wpc, tag);
                }
                fprintf(f, "    ----\n");
                shown_until = e;
            }
        }
        if (shown_until == 0) {
            fprintf(f, "    (kein X/A-Marker im Puffer gefunden)\n");
        }
        fprintf(f, "--- Ende Q9K_RaceRing ---\n");
    }

    fprintf(f, "--- Ende Q9-eigener-Kernel-Zusatzdump ---\n\n");
}

/* Kleine, nebenwirkungsfreie Vorschau fuer den Host-Breakpoint. Der vollstaendige
   Musashi-Disassembler ist im vendorten Build nicht enthalten. Deshalb dekodieren
   wir nur kurze, eindeutige Grundformen; alle anderen Opcodes bleiben als Rohwort.
   Code wird direkt aus ROM/RAM gelesen, nie ueber MMIO-Dispatch. */
static int dbg_peek_code16(const q9_board_t *b, uint32_t addr, uint16_t *out)
{
    uint8_t hi, lo;
    if (!b || !out || (addr & 1u)) return 0;
    if (b->remapped && b->ram && addr < b->ram_len && b->ram_len - addr >= 2u) {
        hi = b->ram[addr];
        lo = b->ram[addr + 1u];
    } else if (b->remapped && b->rom && b->rom_len &&
               addr >= Q9_BOARD_ROM_REMAP_BASE && addr <= Q9_BOARD_ROM_REMAP_TOP) {
        uint32_t off = addr - Q9_BOARD_ROM_REMAP_BASE;
        if (off >= b->rom_len || b->rom_len - off < 2u) return 0;
        hi = b->rom[off];
        lo = b->rom[off + 1u];
    } else if (!b->remapped) {
        uint32_t a0, a1;
        if (!b->rom || !b->rom_len || addr > Q9_BOARD_ROM_MIRROR_TOP) return 0;
        a0 = addr % b->rom_len;
        a1 = (addr + 1u) % b->rom_len;
        hi = b->rom[a0];
        lo = b->rom[a1];
    } else return 0;
    *out = (uint16_t)(((uint16_t)hi << 8) | lo);
    return 1;
}

static int dbg_peek_stack16(const q9_board_t *b, uint32_t addr, uint16_t *out)
{
    if (!b || !out || !b->remapped || (addr & 1u) || !b->ram ||
        addr >= b->ram_len || b->ram_len - addr < 2u) return 0;
    *out = (uint16_t)(((uint16_t)b->ram[addr] << 8) | b->ram[addr + 1u]);
    return 1;
}

static void dbg_format_sr(uint32_t sr, char *out, size_t cap)
{
    snprintf(out, cap, "SR=%04x T1=%u T0=%u S=%u M=%u IPL=%u X=%u N=%u Z=%u V=%u C=%u",
             (unsigned)(sr & 0xffffu), (unsigned)((sr >> 15) & 1u),
             (unsigned)((sr >> 14) & 1u), (unsigned)((sr >> 13) & 1u),
             (unsigned)((sr >> 12) & 1u), (unsigned)((sr >> 8) & 7u),
             (unsigned)((sr >> 4) & 1u), (unsigned)((sr >> 3) & 1u),
             (unsigned)((sr >> 2) & 1u), (unsigned)((sr >> 1) & 1u), (unsigned)(sr & 1u));
}

#ifdef Q9_HAVE_CAPSTONE
static cs_mode dbg_capstone_mode(q9_cpu_type_t cpu_type)
{
    cs_mode mode = CS_MODE_BIG_ENDIAN;
    switch (cpu_type) {
    case Q9_CPU_68000: mode |= CS_MODE_M68K_000; break;
    case Q9_CPU_68010: mode |= CS_MODE_M68K_010; break;
    case Q9_CPU_68EC020:
    case Q9_CPU_68020: mode |= CS_MODE_M68K_020; break;
    case Q9_CPU_68EC030:
    case Q9_CPU_68030: mode |= CS_MODE_M68K_030; break;
    case Q9_CPU_68EC040:
    case Q9_CPU_68LC040:
    case Q9_CPU_68040: mode |= CS_MODE_M68K_040; break;
    default: mode |= CS_MODE_M68K_030; break;
    }
    return mode;
}

static int dbg_format_capstone(const q9_board_t *b, uint32_t pc, q9_cpu_type_t cpu_type,
                               uint16_t opcode, char *out, size_t cap)
{
    uint8_t bytes[16];
    size_t have = 0, count;
    csh handle;
    cs_insn *insn = NULL;
    size_t i;
    for (i = 0; i < sizeof(bytes); i += 2u) {
        uint16_t word;
        uint32_t addr;
        if (pc > UINT32_MAX - (uint32_t)i - 1u) break;
        addr = pc + (uint32_t)i;
        if (!dbg_peek_code16(b, addr, &word)) break;
        bytes[i] = (uint8_t)(word >> 8);
        bytes[i + 1u] = (uint8_t)word;
        have += 2u;
    }
    if (have < 2u || cs_open(CS_ARCH_M68K, dbg_capstone_mode(cpu_type), &handle) != CS_ERR_OK)
        return 0;
    count = cs_disasm(handle, bytes, have, pc, 1u, &insn);
    if (count) {
        /* Capstone uses dc.w for valid-but-unhandled forms on some CPU modes,
           notably 68000 Bcc.B with displacement $FF. Let the local decoder
           handle those instead of presenting them as data. */
        if (strncmp(insn[0].mnemonic, "dc.", 3u) == 0) {
            cs_free(insn, count);
            cs_close(&handle);
            return 0;
        }
        snprintf(out, cap, "NEXT=%08x %04x  %s%s%s", (unsigned)pc, opcode,
                 insn[0].mnemonic, insn[0].op_str[0] ? " " : "", insn[0].op_str);
        cs_free(insn, count);
    }
    cs_close(&handle);
    return count != 0;
}
#endif

static void dbg_format_next_insn(const q9_board_t *b, uint32_t pc, q9_cpu_type_t cpu_type, char *out, size_t cap)
{
    static const char *const cc[16] = {
        "BRA", "BSR", "BHI", "BLS", "BCC", "BCS", "BNE", "BEQ",
        "BVC", "BVS", "BPL", "BMI", "BGE", "BLT", "BGT", "BLE"
    };
    uint16_t op;
    if (!cap) return;
    if (!dbg_peek_code16(b, pc, &op)) {
        snprintf(out, cap, "NEXT=%08x <nicht lesbar>", (unsigned)pc);
        return;
    }
#ifdef Q9_HAVE_CAPSTONE
    if (dbg_format_capstone(b, pc, cpu_type, op, out, cap)) return;
#endif
    if (op == 0x4e71) snprintf(out, cap, "NEXT=%08x %04x  NOP", (unsigned)pc, op);
    else if (op == 0x4e75) snprintf(out, cap, "NEXT=%08x %04x  RTS", (unsigned)pc, op);
    else if (op == 0x4e73) snprintf(out, cap, "NEXT=%08x %04x  RTE", (unsigned)pc, op);
    else if (op == 0x4e77) snprintf(out, cap, "NEXT=%08x %04x  RTR", (unsigned)pc, op);
    else if (op == 0x4e70) snprintf(out, cap, "NEXT=%08x %04x  RESET", (unsigned)pc, op);
    else if (op == 0x4e72) {
        uint16_t imm;
        if (dbg_peek_code16(b, pc + 2u, &imm))
            snprintf(out, cap, "NEXT=%08x %04x  STOP #$%04x", (unsigned)pc, op, imm);
        else snprintf(out, cap, "NEXT=%08x %04x  STOP <imm unlesbar>", (unsigned)pc, op);
    } else if ((op & 0xfff0u) == 0x4e40u)
        snprintf(out, cap, "NEXT=%08x %04x  TRAP #%u", (unsigned)pc, op, op & 15u);
    else if ((op & 0xfff8u) == 0x4e50u) {
        uint16_t disp;
        if (dbg_peek_code16(b, pc + 2u, &disp))
            snprintf(out, cap, "NEXT=%08x %04x  LINK A%u,#%d", (unsigned)pc, op,
                     op & 7u, (int)(int16_t)disp);
        else snprintf(out, cap, "NEXT=%08x %04x  LINK A%u,<disp unlesbar>", (unsigned)pc, op, op & 7u);
    } else if ((op & 0xfff8u) == 0x4e58u)
        snprintf(out, cap, "NEXT=%08x %04x  UNLK A%u", (unsigned)pc, op, op & 7u);
    else if (op == 0x4878u || op == 0x4879u || op == 0x487au) {
        uint16_t hi, lo;
        if (op == 0x487au && dbg_peek_code16(b, pc + 2u, &lo))
            snprintf(out, cap, "NEXT=%08x %04x  PEA $%08x(PC)", (unsigned)pc, op,
                     (unsigned)(pc + 2u + (int16_t)lo));
        else if (op == 0x4878u && dbg_peek_code16(b, pc + 2u, &lo))
            snprintf(out, cap, "NEXT=%08x %04x  PEA $%08x", (unsigned)pc, op,
                     (unsigned)(int32_t)(int16_t)lo);
        else if (op == 0x4879u && dbg_peek_code16(b, pc + 2u, &hi) && dbg_peek_code16(b, pc + 4u, &lo))
            snprintf(out, cap, "NEXT=%08x %04x  PEA $%08x", (unsigned)pc, op,
                     (unsigned)(((uint32_t)hi << 16) | lo));
        else snprintf(out, cap, "NEXT=%08x %04x  PEA <addr unlesbar>", (unsigned)pc, op);
    }
    else if (op == 0x4ebau || op == 0x4efau) {
        uint16_t disp;
        if (dbg_peek_code16(b, pc + 2u, &disp))
            snprintf(out, cap, "NEXT=%08x %04x  %s $%08x(PC)", (unsigned)pc, op,
                     op == 0x4ebau ? "JSR" : "JMP", (unsigned)(pc + 2u + (int16_t)disp));
        else snprintf(out, cap, "NEXT=%08x %04x  %s <disp unlesbar>", (unsigned)pc, op, op == 0x4ebau ? "JSR" : "JMP");
    } else if ((op & 0xfff8u) == 0x4e90u || (op & 0xfff8u) == 0x4ed0u)
        snprintf(out, cap, "NEXT=%08x %04x  %s (A%u)", (unsigned)pc, op,
                 (op & 0x0040u) ? "JMP" : "JSR", op & 7u);
    else if (op == 0x4eb8u || op == 0x4ef8u) {
        uint16_t ext;
        if (dbg_peek_code16(b, pc + 2u, &ext))
            snprintf(out, cap, "NEXT=%08x %04x  %s $%08x", (unsigned)pc, op,
                     op == 0x4ef8u ? "JMP" : "JSR", (unsigned)(int32_t)(int16_t)ext);
        else snprintf(out, cap, "NEXT=%08x %04x  %s <addr unlesbar>", (unsigned)pc, op, op == 0x4ef8u ? "JMP" : "JSR");
    } else if (op == 0x4eb9u || op == 0x4ef9u) {
        uint16_t hi, lo;
        if (dbg_peek_code16(b, pc + 2u, &hi) && dbg_peek_code16(b, pc + 4u, &lo))
            snprintf(out, cap, "NEXT=%08x %04x  %s $%08x", (unsigned)pc, op,
                     op == 0x4ef9u ? "JMP" : "JSR", (unsigned)(((uint32_t)hi << 16) | lo));
        else snprintf(out, cap, "NEXT=%08x %04x  %s <addr unlesbar>", (unsigned)pc, op, op == 0x4ef9u ? "JMP" : "JSR");
    } else if ((op & 0xf100u) == 0x7000u)
        snprintf(out, cap, "NEXT=%08x %04x  MOVEQ #%d,D%u", (unsigned)pc, op,
                 (int)(int8_t)(op & 0xffu), (op >> 9) & 7u);
    else if (((op >> 12) == 1u || (op >> 12) == 2u || (op >> 12) == 3u) &&
             ((op >> 3) & 7u) == 0u && ((op >> 6) & 7u) == 0u) {
        const char *sz = (op >> 12) == 1u ? ".B" : (op >> 12) == 2u ? ".L" : ".W";
        snprintf(out, cap, "NEXT=%08x %04x  MOVE%s D%u,D%u", (unsigned)pc, op, sz, op & 7u, (op >> 9) & 7u);
    } else if (((op >> 12) == 2u || (op >> 12) == 3u) &&
               ((op >> 3) & 7u) == 0u && ((op >> 6) & 7u) == 1u) {
        snprintf(out, cap, "NEXT=%08x %04x  MOVEA%s D%u,A%u", (unsigned)pc, op,
                 (op >> 12) == 2u ? ".L" : ".W", op & 7u, (op >> 9) & 7u);
    } else if (((op & 0xfff8u) == 0x4200u) || ((op & 0xfff8u) == 0x4240u) ||
               ((op & 0xfff8u) == 0x4280u)) {
        const char *sz = (op & 0x00c0u) == 0x0000u ? ".B" : (op & 0x00c0u) == 0x0040u ? ".W" : ".L";
        snprintf(out, cap, "NEXT=%08x %04x  CLR%s D%u", (unsigned)pc, op, sz, op & 7u);
    } else if (((op & 0xfff8u) == 0x4a00u) || ((op & 0xfff8u) == 0x4a40u) ||
               ((op & 0xfff8u) == 0x4a80u)) {
        const char *sz = (op & 0x00c0u) == 0x0000u ? ".B" : (op & 0x00c0u) == 0x0040u ? ".W" : ".L";
        snprintf(out, cap, "NEXT=%08x %04x  TST%s D%u", (unsigned)pc, op, sz, op & 7u);
    } else if ((op & 0xf1ffu) == 0x207cu || (op & 0xf1ffu) == 0x203cu) {
        uint16_t hi, lo;
        if (dbg_peek_code16(b, pc + 2u, &hi) && dbg_peek_code16(b, pc + 4u, &lo)) {
            uint32_t imm = ((uint32_t)hi << 16) | lo;
            if ((op & 0xf1ffu) == 0x207cu)
                snprintf(out, cap, "NEXT=%08x %04x  MOVEA.L #$%08x,A%u", (unsigned)pc, op, imm, (op >> 9) & 7u);
            else
                snprintf(out, cap, "NEXT=%08x %04x  MOVE.L #$%08x,D%u", (unsigned)pc, op, imm, (op >> 9) & 7u);
        } else snprintf(out, cap, "NEXT=%08x %04x  MOVE.L #<imm unlesbar>", (unsigned)pc, op);
    } else if ((op & 0xf1ffu) == 0x307cu) {
        uint16_t imm;
        if (dbg_peek_code16(b, pc + 2u, &imm))
            snprintf(out, cap, "NEXT=%08x %04x  MOVEA.W #$%04x,A%u", (unsigned)pc, op, imm, (op >> 9) & 7u);
        else snprintf(out, cap, "NEXT=%08x %04x  MOVEA.W #<imm unlesbar>", (unsigned)pc, op);
    } else if ((op & 0xf1ffu) == 0x41fau) {
        uint16_t disp;
        if (dbg_peek_code16(b, pc + 2u, &disp))
            snprintf(out, cap, "NEXT=%08x %04x  LEA $%08x(PC),A%u", (unsigned)pc, op,
                     (unsigned)(pc + 2u + (int16_t)disp), (op >> 9) & 7u);
        else snprintf(out, cap, "NEXT=%08x %04x  LEA <disp unlesbar>(PC),A%u", (unsigned)pc, op, (op >> 9) & 7u);
    } else if ((op & 0xf1ffu) == 0x41f9u) {
        uint16_t hi, lo;
        if (dbg_peek_code16(b, pc + 2u, &hi) && dbg_peek_code16(b, pc + 4u, &lo))
            snprintf(out, cap, "NEXT=%08x %04x  LEA $%08x,A%u", (unsigned)pc, op,
                     (unsigned)(((uint32_t)hi << 16) | lo), (op >> 9) & 7u);
        else snprintf(out, cap, "NEXT=%08x %04x  LEA <addr unlesbar>,A%u", (unsigned)pc, op, (op >> 9) & 7u);
    } else if ((op & 0xf0f8u) == 0x50c8u) {
        uint16_t ext;
        static const char *const dbcc[16] = {
            "DBT", "DBRA", "DBHI", "DBLS", "DBCC", "DBCS", "DBNE", "DBEQ",
            "DBVC", "DBVS", "DBPL", "DBMI", "DBGE", "DBLT", "DBGT", "DBLE"
        };
        if (dbg_peek_code16(b, pc + 2u, &ext))
            snprintf(out, cap, "NEXT=%08x %04x  %s D%u,$%08x", (unsigned)pc, op,
                     dbcc[(op >> 8) & 15u], op & 7u, (unsigned)(pc + 2u + (int16_t)ext));
        else snprintf(out, cap, "NEXT=%08x %04x  %s D%u,<disp unlesbar>", (unsigned)pc, op,
                      dbcc[(op >> 8) & 15u], op & 7u);
    } else if ((op & 0xf000u) == 0x5000u && (op & 0x0038u) == 0 && ((op >> 6) & 3u) != 3u) {
        unsigned q = (op >> 9) & 7u;
        unsigned size = (op >> 6) & 3u;
        const char *sz = size == 0 ? ".B" : size == 1 ? ".W" : size == 2 ? ".L" : "";
        if (!q) q = 8;
        snprintf(out, cap, "NEXT=%08x %04x  %sQ%s #%u,D%u", (unsigned)pc, op,
                 (op & 0x0100u) ? "SUB" : "ADD", sz, q, op & 7u);
    } else if ((op & 0xf000u) == 0x6000u) {
        int32_t disp = (int8_t)(op & 0xffu);
        uint32_t base = pc + 2u;
        uint8_t bdisp = (uint8_t)op;
        if (bdisp == 0u) {
            uint16_t ext;
            if (dbg_peek_code16(b, pc + 2u, &ext)) disp = (int16_t)ext;
            else { snprintf(out, cap, "NEXT=%08x %04x  %s <disp unlesbar>", (unsigned)pc, op, cc[(op >> 8) & 15u]); return; }
        } else if (bdisp == 0xffu && cpu_type != Q9_CPU_68000 && cpu_type != Q9_CPU_68010) {
            uint16_t hi, lo;
            if (dbg_peek_code16(b, pc + 2u, &hi) && dbg_peek_code16(b, pc + 4u, &lo))
                disp = (int32_t)(((uint32_t)hi << 16) | lo);
            else { snprintf(out, cap, "NEXT=%08x %04x  %s <disp32 unlesbar>", (unsigned)pc, op, cc[(op >> 8) & 15u]); return; }
        }
        snprintf(out, cap, "NEXT=%08x %04x  %s $%08x", (unsigned)pc, op,
                 cc[(op >> 8) & 15u], (unsigned)(base + disp));
    } else snprintf(out, cap, "NEXT=%08x %04x  .word $%04x (Dekodierung offen)", (unsigned)pc, op, op);
}

static void dbg_dump_kernel_globals(q9_board_t *b, q9_cpu_type_t cpu_type)
{
    /* In eine Datei statt nach stderr schreiben: bei groesseren Dumps (Syscall-Tabellen-Scan,
       D_ExcJmp) geht sonst Text im PTY-Puffer verloren, wenn viele Zeilen ohne Interaktion in
       einem Rutsch geschrieben werden (beobachtet 2026-08-02, s. Q9-OS-RE-Sitzung). Eine
       Textdatei ist robust und lässt sich danach in Ruhe komplett lesen. */
    FILE *f = fopen(DBG_DUMP_FILE, "w");
    if (!f) {
        fprintf(stderr, "\n[q9dbg] konnte %s nicht zum Schreiben oeffnen.\n", DBG_DUMP_FILE);
        return;
    }
    q9_symbol_init_from_env();
    q9_line_init_from_env();

    if (q9_dbg_break_hit) {
        char sym[128] = "", line[192] = "", next[128], flags[160], stack[160] = "Stack@A7:";
        unsigned int i;
        uint32_t sp = q9_dbg_break_regs[15];
        size_t used;
        dbg_format_next_insn(b, q9_dbg_break_pc, cpu_type, next, sizeof(next));
        dbg_format_sr(q9_dbg_break_sr, flags, sizeof(flags));
        for (i = 0; i < 8u; i++) {
            uint16_t word;
            char item[16];
            if (sp > 0xfffffff1u - i * 2u || !dbg_peek_stack16(b, sp + i * 2u, &word)) break;
            snprintf(item, sizeof(item), " %04x", word);
            used = strlen(stack);
            if (used < sizeof(stack)) strncat(stack, item, sizeof(stack) - used - 1u);
        }
        if (i == 0u) strncat(stack, " <nicht lesbar>", sizeof(stack) - strlen(stack) - 1u);
        (void)dbg_symbolize_pc_hint(b, q9_dbg_break_pc, q9_dbg_break_regs[11], sym, sizeof(sym));
        (void)dbg_lookup_line_hint(b, q9_dbg_break_pc, q9_dbg_break_regs[11], line, sizeof(line));
        fprintf(f, "\n--- Host-Breakpoint ---\n"
                   "  PC=%08x  letzte Instruktion=%08x%s%s%s%s%s\n",
                (unsigned)q9_dbg_break_pc, (unsigned)q9_dbg_break_from_pc,
                sym[0] ? "  " : "", sym[0] ? sym : "",
                line[0] ? "  [" : "", line[0] ? line : "", line[0] ? "]" : "");
        for (i = 0; i < 8u; i += 4u)
            fprintf(f, "  D%u=%08x D%u=%08x D%u=%08x D%u=%08x\n",
                    i, (unsigned)q9_dbg_break_regs[i], i + 1u,
                    (unsigned)q9_dbg_break_regs[i + 1u], i + 2u,
                    (unsigned)q9_dbg_break_regs[i + 2u], i + 3u,
                    (unsigned)q9_dbg_break_regs[i + 3u]);
        for (i = 0; i < 8u; i += 4u)
            fprintf(f, "  A%u=%08x A%u=%08x A%u=%08x A%u=%08x\n",
                    i, (unsigned)q9_dbg_break_regs[8u + i], i + 1u,
                    (unsigned)q9_dbg_break_regs[9u + i], i + 2u,
                    (unsigned)q9_dbg_break_regs[10u + i], i + 3u,
                    (unsigned)q9_dbg_break_regs[11u + i]);
        fprintf(f, "  %s USP=%08x ISP=%08x MSP=%08x\n  %s\n  %s\n"
                   "--- Ende Host-Breakpoint ---\n",
                flags, (unsigned)q9_dbg_break_usp, (unsigned)q9_dbg_break_isp,
                (unsigned)q9_dbg_break_msp, next, stack);
        fprintf(stderr, "\n[q9dbg] Breakpoint PC=%08x  letzte Instruktion=%08x%s%s%s%s%s\n"
                        "  D0=%08x D1=%08x D2=%08x D3=%08x\n"
                        "  D4=%08x D5=%08x D6=%08x D7=%08x\n"
                        "  A0=%08x A1=%08x A2=%08x A3=%08x\n"
                        "  A4=%08x A5=%08x A6=%08x A7=%08x\n"
                        "  %s USP=%08x ISP=%08x MSP=%08x\n  %s\n  %s\n",
                (unsigned)q9_dbg_break_pc, (unsigned)q9_dbg_break_from_pc,
                sym[0] ? "  " : "", sym[0] ? sym : "",
                line[0] ? "  [" : "", line[0] ? line : "", line[0] ? "]" : "",
                (unsigned)q9_dbg_break_regs[0], (unsigned)q9_dbg_break_regs[1],
                (unsigned)q9_dbg_break_regs[2], (unsigned)q9_dbg_break_regs[3],
                (unsigned)q9_dbg_break_regs[4], (unsigned)q9_dbg_break_regs[5],
                (unsigned)q9_dbg_break_regs[6], (unsigned)q9_dbg_break_regs[7],
                (unsigned)q9_dbg_break_regs[8], (unsigned)q9_dbg_break_regs[9],
                (unsigned)q9_dbg_break_regs[10], (unsigned)q9_dbg_break_regs[11],
                (unsigned)q9_dbg_break_regs[12], (unsigned)q9_dbg_break_regs[13],
                (unsigned)q9_dbg_break_regs[14], (unsigned)q9_dbg_break_regs[15],
                flags, (unsigned)q9_dbg_break_usp, (unsigned)q9_dbg_break_isp,
                (unsigned)q9_dbg_break_msp, next, stack);
    }

    dbg_dump_q9kernel_extras(b, f);

    /* Diagnose (2026-09-04): DUART-Interruptzustand und die Polling-Tabelle
       des Q9-eigenen Kernels ($1500, 16 Eintraege a 20 Byte:
       Vektor/Prio/ISR/statisch/Port). Zweck: einen Interrupt-Sturm
       einordnen -- feuert die Quelle dauerhaft, und mit welchem Kontext
       ruft der Dispatcher die ISR auf? */
    {
        uint32_t i;

        fprintf(f, "\n--- DUART/IRQ-Zustand ---\n  IMR=%02x  IVR=%02x\n",
                (unsigned)b->uart_imr, (unsigned)b->uart_ivr);
        /* Steht wirklich etwas im Empfangs-FIFO? Bei IMR-Bit1 (RxRDY) meldet
           die Emulation genau dann Interrupt -- ein voller FIFO, den niemand
           leert, ergibt einen Dauerinterrupt. */
        fprintf(f, "  RX-FIFO: count=%u head=%u tail=%u overflow=%u\n",
                (unsigned)b->uart_rx_count, (unsigned)b->uart_rx_head,
                (unsigned)b->uart_rx_tail, (unsigned)b->uart_rx_overflow);
        {
            extern uint8_t  q9_dbg_rhra_log[];
            extern uint32_t q9_dbg_rhra_pc[];
            extern uint32_t q9_dbg_rhra_count;
            uint32_t rk, rstart = (q9_dbg_rhra_count > 32u) ? (q9_dbg_rhra_count - 32u) : 0u;
            fprintf(f, "  RHRA reads: %u gesamt. Letzte %u:\n", (unsigned)q9_dbg_rhra_count, (unsigned)(q9_dbg_rhra_count - rstart));
            for (rk = rstart; rk < q9_dbg_rhra_count && rk < 512u; rk++) {
                fprintf(f, "    [%3u] ch=0x%02x ('%c') pc=0x%08x\n",
                        (unsigned)rk, (unsigned)q9_dbg_rhra_log[rk],
                        (q9_dbg_rhra_log[rk] >= 32 && q9_dbg_rhra_log[rk] < 127) ? q9_dbg_rhra_log[rk] : '.',
                        (unsigned)q9_dbg_rhra_pc[rk]);
            }
        }
        fputs("  Polling-Tabelle (belegte Eintraege):\n", f);
        for (i = 0; i < 16u; i++) {
            uint32_t e   = 0x1500u + i * 20u;
            uint32_t vec = q9_board_read32(b, e);

            if (vec != 0) {
                fprintf(f, "    [%2u] Vektor=%-3u ISR=%08x statisch=%08x Port=%08x\n",
                        (unsigned)i, (unsigned)vec,
                        (unsigned)q9_board_read32(b, e + 8u),
                        (unsigned)q9_board_read32(b, e + 12u),
                        (unsigned)q9_board_read32(b, e + 16u));
            }
        }
        {
            extern uint32_t q9_dbg_ackvec[256], q9_dbg_acklevel[8];
            uint32_t k;

            fputs("  Interrupt-Acknowledge -- gelieferte Vektoren:\n", f);
            for (k = 0; k < 256u; k++) {
                if (q9_dbg_ackvec[k]) {
                    fprintf(f, "    Vektor %3u : %u mal\n", (unsigned)k,
                            (unsigned)q9_dbg_ackvec[k]);
                }
            }
            fputs("  ... nach Pegel:\n", f);
            for (k = 0; k < 8u; k++) {
                if (q9_dbg_acklevel[k]) {
                    fprintf(f, "    Level %u : %u mal\n", (unsigned)k,
                            (unsigned)q9_dbg_acklevel[k]);
                }
            }
        }
        fputs("--- Ende DUART/IRQ-Zustand ---\n", f);
    }

    /* Diagnose (2026-09-04): die Systemglobals, an denen der I/O-Weg haengt.
       ACHTUNG bei den Offsets: die Reihenfolge in Q9-OS/src/q9sysglob.a naiv
       durchzuzaehlen ergibt Werte, die um $1C ZU NIEDRIG sind (verifiziert an
       drei Punkten: D_Proc=$4C, D_SysRom=$64, D_SysDis=$3A4). Genau dieser
       Zaehlfehler hat schon einmal dazu gefuehrt, dass $64 fuer D_DevTbl
       gehalten wurde -- es ist D_SysRom. */
    {
        uint32_t devtbl = q9_board_read32(b, 0x80u);   /* D_DevTbl  */
        uint32_t sysrom = q9_board_read32(b, 0x64u);   /* D_SysRom  */
        uint32_t excjmp = q9_board_read32(b, 0x68u);   /* D_ExcJmp  */
        uint32_t i;

        fputs("\n--- Systemglobals (I/O-relevant) ---\n", f);
        fprintf(f, "  D_SysRom($64)=%08x  D_ExcJmp($68)=%08x  D_DevTbl($80)=%08x\n",
                (unsigned)sysrom, (unsigned)excjmp, (unsigned)devtbl);
        if (devtbl != 0 && devtbl < BOARD_RAM_BYTES) {
            fputs("  Geraetetabelle (erste 4 Eintraege a 16 Byte):\n", f);
            for (i = 0; i < 4u; i++) {
                uint32_t e = devtbl + i * 16u;
                fprintf(f, "    [%u] %08x %08x %08x %08x\n", (unsigned)i,
                        (unsigned)q9_board_read32(b, e),
                        (unsigned)q9_board_read32(b, e + 4u),
                        (unsigned)q9_board_read32(b, e + 8u),
                        (unsigned)q9_board_read32(b, e + 12u));
            }
        } else {
            fputs("  D_DevTbl ist LEER oder unplausibel -- I$Attach hat sie nie gefuellt.\n", f);
        }
        fputs("--- Ende Systemglobals ---\n", f);
    }

    /* Diagnose (2026-09-04): Exception-Mitschrift des Q9-eigenen Kernels.
       Q9K_ExcTrap (Q9-OS q9kernel_entry.a) legt bei jeder Exception einen
       festen Satz Felder ab $144020 ab. Sie hier auszugeben erspart es, den
       Kernel selbst mit Diagnose-Ausgaben zu versehen -- was bei diesem Kernel
       nachweislich das Symptom verschiebt (jede Aenderung der Modulgroesse
       verschiebt Ladeadressen und Interrupt-Zeitpunkte). */
    {
        uint32_t sr   = q9_board_read16(b, 0x144020u);
        uint32_t pc   = q9_board_read32(b, 0x144024u);
        uint32_t fmt  = q9_board_read16(b, 0x144028u);
        uint32_t a6   = q9_board_read32(b, 0x14402Cu);
        uint32_t sp   = q9_board_read32(b, 0x144030u);
        uint32_t ret0 = q9_board_read32(b, 0x144034u);
        uint32_t ret1 = q9_board_read32(b, 0x144038u);

        fputs("\n--- Q9K_ExcTrap-Mitschrift (0 = keine Exception aufgetreten) ---\n", f);
        fprintf(f, "  Vektor=%u (Fmt/Vektor-Wort %04x)  SR=%04x\n",
                (unsigned)((fmt & 0x0FFFu) / 4u), (unsigned)fmt, (unsigned)sr);
        fprintf(f, "  PC=%08x  A6=%08x  SP=%08x\n",
                (unsigned)pc, (unsigned)a6, (unsigned)sp);
        fprintf(f, "  Stack darunter: %08x %08x\n", (unsigned)ret0, (unsigned)ret1);
        {   /* Register und Stackauszug -- Q9K_ExcTrap sichert sie laengst
               ($144040 a0/a1, $144048 a2-a4, $144054 d0-d7, $144080 64 Byte
               Stack); sie auch auszugeben erspart einen weiteren Lauf. */
            uint32_t z;

            fprintf(f, "  A0=%08x A1=%08x  A2=%08x A3=%08x A4=%08x\n",
                    (unsigned)q9_board_read32(b, 0x144040u),
                    (unsigned)q9_board_read32(b, 0x144044u),
                    (unsigned)q9_board_read32(b, 0x144048u),
                    (unsigned)q9_board_read32(b, 0x14404Cu),
                    (unsigned)q9_board_read32(b, 0x144050u));
            fputs("  D0-D7:", f);
            for (z = 0u; z < 8u; z++) {
                fprintf(f, " %08x", (unsigned)q9_board_read32(b, 0x144054u + z * 4u));
            }
            fputs("\n  Stack ab SP:", f);
            for (z = 0u; z < 16u; z++) {
                if (z == 8u) {
                    fputs("\n              ", f);
                }
                fprintf(f, " %08x", (unsigned)q9_board_read32(b, 0x144080u + z * 4u));
            }
            fputc('\n', f);
            /* The exception frame is already gone by the time Q9K_ExcTrap
               records it.  Keep the live process-stack words around the
               saved SP as well; this distinguishes a bad RTS return address
               from corruption of the exception frame itself. */
            if (sp < BOARD_RAM_BYTES - 32u) {
                fputs("  Live-Stack um SP:", f);
                for (z = 0u; z < 8u; z++) {
                    fprintf(f, " %08x", (unsigned)q9_board_read32(b, sp + z * 4u));
                }
                fputc('\n', f);
            }
        }
        {   /* Code rund um den Exception-PC direkt aus dem LAUFENDEN Speicher.
               Die Moduldatei statisch zu lesen fuehrt in die Irre, sobald
               ueber die Instruktionsgrenzen Unklarheit besteht -- hier steht,
               was die CPU wirklich vorgefunden hat. */
            uint32_t base = (pc >= 24u) ? (pc - 24u) : 0u;
            uint32_t z;

            fprintf(f, "  Code um den PC (ab %08x):\n", (unsigned)base);
            for (z = 0; z < 48u; z += 16u) {
                unsigned c;
                fprintf(f, "    %08x:", (unsigned)(base + z));
                for (c = 0; c < 16u; c += 2u) {
                    fprintf(f, " %04x", (unsigned)q9_board_read16(b, base + z + c));
                }
                fputc('\n', f);
            }
        }
        fputs("--- Ende Exception-Mitschrift ---\n", f);
    }

    /* Diagnose (2026-09-03): was tatsaechlich auf THRA geschrieben wurde, plus
       CPU-Zustand beim selben Zugriff -- s. duart68681.h. Weichen Buswert und
       d0.b voneinander ab, entsteht eine Verstuemmelung erst beim Schreiben;
       sind sie gleich, hat der Gast den Wert schon falsch im Register. */
    {
        uint32_t n = q9_dbg_thra_count;
        uint32_t i;

        if (n > Q9_DBG_THRA_LOG_SIZE) {
            n = Q9_DBG_THRA_LOG_SIZE;
        }
        fprintf(f, "\n--- THRA-Mitschrift: %u Bytes geschrieben (aufgezeichnet: %u) ---\n",
                (unsigned)q9_dbg_thra_count, (unsigned)n);
        for (i = 0; i < n; i++) {
            uint8_t c = q9_dbg_thra_log[i];
            fputc((c >= 0x20u && c < 0x7fu) ? (int)c : '.', f);
        }
        fputs("\n  Abweichungen Buswert/d0 (erste 32):\n", f);
        {
            uint32_t shown = 0;
            for (i = 0; i < n && shown < 32u; i++) {
                if (q9_dbg_thra_log[i] != q9_dbg_thra_d0[i]) {
                    fprintf(f, "    [%3u] bus=%02x d0=%02x pc=%08x\n", (unsigned)i,
                            (unsigned)q9_dbg_thra_log[i], (unsigned)q9_dbg_thra_d0[i],
                            (unsigned)q9_dbg_thra_pc[i]);
                    shown++;
                }
            }
            fprintf(f, "    Abweichungen gesamt unter %u: %u\n", (unsigned)n, (unsigned)shown);
        }
        fputs("--- Ende THRA-Mitschrift ---\n", f);
    }

    /* Diagnose: Instruktionsspur vor der Anomalie (nur mit Q9_TRACE_INSTR=1
       gefuellt, s. m68krt.h). Aeltester Eintrag zuerst. */
    if (q9_dbg_tr_fill != 0u) {
        uint32_t k;

        fprintf(f, "\n--- Instruktionsspur (frozen=%d, %u Eintraege, aeltester zuerst) ---\n",
                q9_dbg_tr_frozen, (unsigned)q9_dbg_tr_fill);
        for (k = 0; k < q9_dbg_tr_fill; k++) {
            uint32_t idx = (q9_dbg_tr_head + Q9_DBG_TR_SIZE - q9_dbg_tr_fill + k) % Q9_DBG_TR_SIZE;
            {
                char sym[96] = "";
                char line[160] = "";
                (void)dbg_symbolize_pc_hint(b, q9_dbg_tr_pc[idx], q9_dbg_tr_a3[idx], sym, sizeof(sym));
                (void)dbg_lookup_line_hint(b, q9_dbg_tr_pc[idx], q9_dbg_tr_a3[idx], line, sizeof(line));
                fprintf(f, "  pc=%08x%s%s%s%s%s%s d0=%08x a0=%08x a3=%08x a4=%08x sp=%08x d1=%08x d3=%08x d4=%08x\n",
                    (unsigned)q9_dbg_tr_pc[idx], sym[0] ? " (" : "", sym[0] ? sym : "", sym[0] ? ")" : "",
                    line[0] ? " [" : "", line[0] ? line : "", line[0] ? "]" : "",
                    (unsigned)q9_dbg_tr_d0[idx],
                    (unsigned)q9_dbg_tr_a0[idx], (unsigned)q9_dbg_tr_a3[idx], (unsigned)q9_dbg_tr_a4[idx], (unsigned)q9_dbg_tr_sp[idx],
                    (unsigned)q9_dbg_tr_d1[idx], (unsigned)q9_dbg_tr_d3[idx], (unsigned)q9_dbg_tr_d4[idx]);
            }
        }
        fputs("--- Ende Instruktionsspur ---\n", f);
    }

    /* Diagnose: A6-Aenderungs-Ringpuffer (2026-09-13, Fortsetzung 55/56,
       s. m68krt.h) -- nur mit Q9_TRACE_INSTR=1 gefuellt, unabhaengig vom
       eingefrorenen Zustand der Instruktionsspur oben (deshalb eigenes
       "if", nicht an q9_dbg_tr_fill gekoppelt). Aeltester Eintrag zuerst. */
    if (q9_dbg_a6_n != 0u) {
        uint32_t fill = (q9_dbg_a6_n < Q9_DBG_A6_SIZE) ? q9_dbg_a6_n : Q9_DBG_A6_SIZE;
        uint32_t k;

        fprintf(f, "\n--- A6-Aenderungen (Q9_A6TRACE_LO/_HI, %u Eintraege im Puffer, %u gesamt) ---\n",
                (unsigned)fill, (unsigned)q9_dbg_a6_n);
        for (k = 0; k < fill; k++) {
            uint32_t idx = (q9_dbg_a6_n - fill + k) % Q9_DBG_A6_SIZE;
            fprintf(f, "  #%-6u pc=%08x a6: %08x -> %08x sp=%08x a0=%08x\n",
                    (unsigned)(q9_dbg_a6_n - fill + k + 1u),
                    (unsigned)q9_dbg_a6_pc[idx], (unsigned)q9_dbg_a6_old[idx],
                    (unsigned)q9_dbg_a6_new[idx], (unsigned)q9_dbg_a6_sp[idx],
                    (unsigned)q9_dbg_a6_a0[idx]);
        }
        fputs("--- Ende A6-Aenderungen ---\n", f);
    }

    /* NACHTRAG Fortsetzung 56: gezielter PC-Treffer-Ringpuffer (Q9_PCHIT_ADDR),
     * s. m68krt.h/m68krt.c. */
    if (q9_dbg_pchit_n != 0u) {
        uint32_t fill = (q9_dbg_pchit_n < Q9_DBG_PCHIT_SIZE) ? q9_dbg_pchit_n : Q9_DBG_PCHIT_SIZE;
        uint32_t k;

        fprintf(f, "\n--- PC-Treffer (Q9_PCHIT_ADDR), %u Eintraege im Puffer, %u gesamt ---\n",
                (unsigned)fill, (unsigned)q9_dbg_pchit_n);
        for (k = 0; k < fill; k++) {
            uint32_t idx = (q9_dbg_pchit_n - fill + k) % Q9_DBG_PCHIT_SIZE;
            fprintf(f, "  #%-6u a6=%08x block[0]=%08x block[4]=%08x block[8]=%08x\n",
                    (unsigned)(q9_dbg_pchit_n - fill + k + 1u),
                    (unsigned)q9_dbg_pchit_a0[idx], (unsigned)q9_dbg_pchit_a1[idx],
                    (unsigned)q9_dbg_pchit_mem4[idx], (unsigned)q9_dbg_pchit_mem8[idx]);
        }
        fputs("--- Ende PC-Treffer ---\n", f);
    }

    {
        /* Stackbereich bei jedem Dispatcher-Eintritt, ZUM ZEITPUNKT des
           Eintritts im Hook gesichert (s. m68krt.c). Daran laesst sich die
           Lage des Exception-Frames ablesen: gesucht ist das Format-/Vektor-
           Wort, davor stehen PC und SR des unterbrochenen Codes. */
        if (q9_dbg_ent_n != 0u) {
            uint32_t e, w;

            fprintf(f, "\n--- Stack bei Dispatcher-Eintritt (%u erfasst) ---\n",
                    (unsigned)q9_dbg_ent_n);
            for (e = 0; e < q9_dbg_ent_n; e++) {
                fprintf(f, "  [%2u] sp=%08x:", (unsigned)e, (unsigned)q9_dbg_ent_sp[e]);
                for (w = 0; w < Q9_DBG_ENT_WORDS; w++) {
                    fprintf(f, " %04x", (unsigned)q9_dbg_ent_stk[e][w]);
                }
                fputc(0x0a, f);
            }
            fputs("--- Ende Stack bei Eintritt ---\n", f);
        }

            /* Dasselbe unmittelbar vor dem RTE. Weicht eine Zeile von der
               gleichnamigen Eintritts-Zeile ab, wurde der Frame waehrend des
               Durchlaufs ueberschrieben -- genau das erklaert einen RTE, der nicht
               dorthin springt, wo sein Frame hinzeigt. */
            if (q9_dbg_exi_n != 0u) {
                uint32_t e, w;

                fprintf(f, "\n--- Stack vor dem RTE (%u erfasst) ---\n",
                        (unsigned)q9_dbg_exi_n);
                for (e = 0; e < q9_dbg_exi_n; e++) {
                    fprintf(f, "  [%2u] sp=%08x:", (unsigned)e, (unsigned)q9_dbg_exi_sp[e]);
                    for (w = 0; w < Q9_DBG_ENT_WORDS; w++) {
                        fprintf(f, " %04x", (unsigned)q9_dbg_exi_stk[e][w]);
                    }
                    fputc(0x0a, f);
                }
                fputs("--- Ende Stack vor dem RTE ---\n", f);
            }

                /* Wo schlaegt der Board-Timer zu? Trifft er einen PC INNERHALB des
                   IRQ-Dispatchers, wird dessen halb aufgebauter Stack im
                   Prozessdeskriptor gesichert und spaeter wieder aufgesetzt -- genau
                   das erklaert einen Dispatcher-Ausgang ohne zugehoerigen Eingang. */
                {
                    uint32_t t;

                    fprintf(f, "\n--- Timer-Interrupts: %u gesamt, davon %u im IRQ-Dispatcher ---\n",
                            (unsigned)q9_dbg_tmr_total, (unsigned)q9_dbg_tmr_indisp);
                    for (t = 0; t < q9_dbg_tmr_indisp && t < 8u; t++) {
                        fprintf(f, "    unterbrochener PC: %08x\n", (unsigned)q9_dbg_tmr_pcs[t]);
                    }

    fprintf(f, "--- Weckpfad der sc68681-ISR: Block betreten %u mal, F$Send %u mal ---\n",
            (unsigned)q9_dbg_wake_enter, (unsigned)q9_dbg_wake_send);

    /* Exception-Vektortabelle: welche Slots zeigen in den IRQ-Dispatcher?
       Ein Slot, der NICHT auf dessen Einstieg ($795c) zeigt, sondern
       mitten hinein, erklaert einen Durchlauf ohne einleitendes movem. */
    {
        uint32_t tb = q9_board_read32(b, 0x68u);
        uint32_t v;
        fprintf(f, "\n--- Vektorslots mit Ziel im IRQ-Dispatcher (Tabelle @%08x) ---\n",
                (unsigned)tb);
        if (tb != 0u && tb < BOARD_RAM_BYTES) {
            for (v = 0; v < 256u; v++) {
                uint32_t h = q9_board_read32(b, tb + v * 4u);
                if (h >= 0x7950u && h <= 0x79e0u) {
                    fprintf(f, "    Vektor %3u -> %08x%s\n", (unsigned)v, (unsigned)h,
                            (h == 0x795cu) ? "  (Einstieg, ok)" : "  <== MITTEN HINEIN");
                }
            }
        }
    }
                }
    }

    uint32_t v0 = q9_board_read32(b, 0);

    fprintf(f, "physisch @0x00000000 = %08x (Kandidat System-Global-Zeiger)\n", v0);
    if (v0 == 0 || v0 >= BOARD_RAM_BYTES) {
        fprintf(f, "Wert ausserhalb 0..%uM RAM -- kein plausibler Zeiger, breche ab.\n",
                BOARD_RAM_BYTES / (1024u * 1024u));
        fclose(f);
        fprintf(stderr, "\n[q9dbg] Dump (abgebrochen) geschrieben nach %s\n", DBG_DUMP_FILE);
        return;
    }
    uint32_t excjmp = q9_board_read32(b, v0 + 0x68);
    uint32_t sysdis = q9_board_read32(b, v0 + 0x3a4);
    uint32_t usrdis = q9_board_read32(b, v0 + 0x3a8);

    fprintf(f, "D_ExcJmp   @+0x68  = %08x\n", excjmp);
    fprintf(f, "D_SysDis   @+0x3a4 = %08x\n", sysdis);
    fprintf(f, "D_UsrDis   @+0x3a8 = %08x\n", usrdis);
    fprintf(f, "(0x8e4)    @+0x8e4 = %08x\n", q9_board_read32(b, v0 + 0x8e4));
    fprintf(f, "32 Byte ab System-Global-Basis:\n ");
    for (int i = 0; i < 32; i++) {
        fprintf(f, "%02x ", q9_board_read8(b, v0 + (uint32_t)i));
        if (i == 15) fprintf(f, "\n ");
    }
    fprintf(f, "\n");

    /* Syscall-Tabellen scannen: 256 Eintraege x 4 Byte je Primaerarray (0x000-0x3FF ab sysdis/
       usrdis). Slot 0 wird als Basiswert fuer "nicht registriert/Fehler-Stub" angenommen (laut
       RE-Fund fast alle Eintraege identisch); nur Ausreisser (= tatsaechlich registrierte
       Funktionsnummern) werden gedruckt, sonst waeren 256 Zeilen ueberwiegend Rauschen. */
    for (int t = 0; t < 2; t++) {
        uint32_t base = t == 0 ? sysdis : usrdis;
        uint32_t baseline;
        int      outliers = 0;

        if (base == 0 || base >= BOARD_RAM_BYTES) {
            fprintf(f, "%s unplausibel, ueberspringe Scan.\n", t == 0 ? "D_SysDis" : "D_UsrDis");
            continue;
        }
        baseline = q9_board_read32(b, base);
        fprintf(f, "%s-Primaerarray Scan (Basiswert Slot0=%08x, nur Abweichungen):\n",
                t == 0 ? "D_SysDis" : "D_UsrDis", baseline);
        for (int i = 0; i < 256; i++) {
            uint32_t v = q9_board_read32(b, base + (uint32_t)(i * 4));
            if (v != baseline) {
                fprintf(f, "  Slot %3d (0x%02x) = %08x\n", i, i, v);
                outliers++;
            }
        }
        if (outliers == 0) fprintf(f, "  (keine Abweichungen -- alle Slots = Basiswert)\n");
    }

    /* D_ExcJmp: 256 Eintraege x 10 Byte, Format bereits geklaert (Q9-OS-RE-Sitzung 2026-08-02):
       PEA (vektor*4+8).W ; JMP.L <ziel> -- <ziel> ist die tatsaechliche Dispatcher-Adresse.
       Kernel-Basis wird aus dem Fehler-Stub-Mehrheitswert der Syscall-Tabelle abgeleitet
       (Fehler-Stub des Kernel-Moduls), damit direkt
       <ziel>-Kernel-Basis mit ausgegeben wird -- das laesst sich sofort gegen die bekannten
       Q9_disp_*-Offsets (0x180/0x452/0x472/0x488/0x5d0/0x888/0x8d0/0xba4) abgleichen. Alle
       Vektoren 2-63 (kompletter dokumentierter Bereich) plus ein paar Stichproben aus dem
       User-Defined-Bereich (64-255). */
    if (excjmp != 0 && excjmp < BOARD_RAM_BYTES) {
        /* Fehler-Stub-Mehrheitswert der Syscall-Tabelle als Kernel-Basis-Referenz (haeufigster
           Wert im D_SysDis-Array, s. Scan oben -- hier zur Einfachheit erneut ermittelt statt
           durchgereicht). */
        uint32_t counts[256];
        uint32_t vals[256];
        int      n = 0;
        for (int i = 0; i < 256; i++) {
            uint32_t v = q9_board_read32(b, sysdis + (uint32_t)(i * 4));
            int      found = 0;
            for (int j = 0; j < n; j++) {
                if (vals[j] == v) { counts[j]++; found = 1; break; }
            }
            if (!found && n < 256) { vals[n] = v; counts[n] = 1; n++; }
        }
        uint32_t stub = vals[0];
        {
            uint32_t best = 0;
            for (int j = 0; j < n; j++) if (counts[j] > best) { best = counts[j]; stub = vals[j]; }
        }
        uint32_t kbase = stub - 0x1380;
        fprintf(f, "Fehler-Stub-Mehrheitswert = %08x -> Kernel-Basis (angenommen -0x1380) = %08x\n",
                stub, kbase);

        /* WICHTIG: D_ExcJmp ist 0-indiziert ab Vektor 2 (Vektoren 0/1 = Reset-SSP/PC laufen nie
           ueber diese Tabelle) -- Array-Index = Vektor-2. Frueherer Off-by-2-Fehler (Vektor direkt
           als Index benutzt) durch Live-Vergleich mit den bekannten Q9_disp_*-Adressen gefunden
           und hier korrigiert (Q9-OS-RE-Sitzung 2026-08-02). */
        fprintf(f, "D_ExcJmp-Eintraege, Format PEA (v).W;JMP.L ziel, entschluesselt:\n");
        for (int vec = 2; vec <= 63; vec++) {
            uint32_t entry = excjmp + (uint32_t)((vec - 2) * 10);
            uint8_t  raw[10];
            for (int i = 0; i < 10; i++) raw[i] = q9_board_read8(b, entry + (uint32_t)i);
            uint32_t pea_val = ((uint32_t)raw[2] << 8) | raw[3];
            uint32_t target  = ((uint32_t)raw[6] << 24) | ((uint32_t)raw[7] << 16)
                              | ((uint32_t)raw[8] << 8) | raw[9];
            long     rel     = (long)target - (long)kbase;
            fprintf(f, "  Vektor %3d: pea=%04x target=%08x target-kbase=%+06ld (0x%lx)\n",
                    vec, pea_val, target, rel, rel);
        }
        fprintf(f, "Stichproben User-Defined-Bereich:\n");
        {
            static const int samples[] = { 64, 90, 128, 180, 200, 255 };
            for (unsigned si = 0; si < sizeof(samples) / sizeof(samples[0]); si++) {
                int      vec   = samples[si];
                uint32_t entry = excjmp + (uint32_t)((vec - 2) * 10);
                uint8_t  raw[10];
                for (int i = 0; i < 10; i++) raw[i] = q9_board_read8(b, entry + (uint32_t)i);
                uint32_t pea_val = ((uint32_t)raw[2] << 8) | raw[3];
                uint32_t target  = ((uint32_t)raw[6] << 24) | ((uint32_t)raw[7] << 16)
                                  | ((uint32_t)raw[8] << 8) | raw[9];
                long     rel     = (long)target - (long)kbase;
                fprintf(f, "  Vektor %3d: pea=%04x target=%08x target-kbase=%+06ld (0x%lx)\n",
                        vec, pea_val, target, rel, rel);
            }
        }
    }

    fclose(f);
    fprintf(stderr, "\n[q9dbg] Dump geschrieben nach %s\n", DBG_DUMP_FILE);
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: q9_streq_ci
// Desc.:    Kleiner Gross-/Kleinschreibungs-unabhaengiger String-Vergleich (kein strcasecmp -- das
//           ist POSIX/BSD, nicht garantiert C99/ueberall verfuegbar) fuer q9_parse_hostfwd.
//────────────────────────────────────────────────────────────────────────────────────────────────
static int q9_streq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: q9_parse_hostfwd
// Desc.:    5.14: net_hostfwd aus der .q9-Config ("tcp:2323:23,udp:5000:5000", s. boardcfg.h) in
//           ein q9_slirp_hostfwd_t-Array zerlegen. Fehlerhafte Eintraege werden einzeln auf stderr
//           gemeldet und uebersprungen statt den ganzen Boot abzubrechen -- ein Tippfehler in EINER
//           Portweiterleitung soll nicht den kompletten Emulator-Start verhindern.
//────────────────────────────────────────────────────────────────────────────────────────────────
static int q9_parse_hostfwd(const char *s, q9_slirp_hostfwd_t *out, int max)
{
    char buf[256];
    char *tok, *saveptr = NULL;
    int   count = 0;

    if (!s || !s[0]) {
        return 0;
    }
    {
        size_t n = strlen(s);
        if (n >= sizeof(buf)) n = sizeof(buf) - 1u;
        memcpy(buf, s, n);
        buf[n] = '\0';
    }
    for (tok = strtok_r(buf, ",", &saveptr); tok && count < max; tok = strtok_r(NULL, ",", &saveptr)) {
        char proto[8];
        unsigned hp = 0, gp = 0;
        if (sscanf(tok, "%7[a-zA-Z]:%u:%u", proto, &hp, &gp) == 3 && hp <= 65535u && gp <= 65535u &&
            (q9_streq_ci(proto, "tcp") || q9_streq_ci(proto, "udp"))) {
            out[count].is_udp     = q9_streq_ci(proto, "udp");
            out[count].host_port  = (uint16_t)hp;
            out[count].guest_port = (uint16_t)gp;
            count++;
        } else {
            fprintf(stderr, "q9board: net_hostfwd-Eintrag ignoriert (Format tcp|udp:hostport:gastport): '%s'\n",
                    tok);
        }
    }
    return count;
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: q9_board_resolve_cpu
// Desc.:    Q9FLUX_EDITOR_de.md 4.1: bildet den rohen [board]-Key "cpu" (boardcfg.h, bereits von
//           boardcfg.c gegen die Whitelist geprueft) auf m68krt.h's q9_cpu_type_t ab. Leerer/nicht
//           gesetzter String -> Q9_CPU_68030 (bisheriger Default, echte Q9-Hardware). Bewusst HIER
//           statt in boardcfg.c: boardcfg.c bleibt schlank und kennt m68krt.h nicht (s. dortiger
//           Kopfkommentar) -- diese Funktion ist der einzige Ort, der beide Seiten kennt.
// Call:     q9_cpu_type_t t = q9_board_resolve_cpu(cfg ? cfg->cpu : "");
//────────────────────────────────────────────────────────────────────────────────────────────────
static q9_cpu_type_t q9_board_resolve_cpu(const char *cpu_str)
{
    if (!cpu_str || !cpu_str[0]) { return Q9_CPU_68030; }
    if (q9_streq_ci(cpu_str, "68000"))   { return Q9_CPU_68000;   }
    if (q9_streq_ci(cpu_str, "68010"))   { return Q9_CPU_68010;   }
    if (q9_streq_ci(cpu_str, "68020"))   { return Q9_CPU_68020;   }
    if (q9_streq_ci(cpu_str, "68ec020")) { return Q9_CPU_68EC020; }
    if (q9_streq_ci(cpu_str, "68ec030")) { return Q9_CPU_68EC030; }
    if (q9_streq_ci(cpu_str, "68040"))   { return Q9_CPU_68040;   }
    if (q9_streq_ci(cpu_str, "68ec040")) { return Q9_CPU_68EC040; }
    if (q9_streq_ci(cpu_str, "68lc040")) { return Q9_CPU_68LC040; }
    return Q9_CPU_68030;                              /* "68030" und jeder unbekannte Rest (kann
                                                          dank boardcfg.c-Whitelist eigentlich nur
                                                          "68030" oder leer sein) */
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: q9_board_validate_no_overlap
// Desc.:    5.18-Fortsetzung (2026-08-14): prueft ALLE registrierten Geraete paarweise auf echte
//           Adressfenster-Ueberlappung (echte Byte-Bereiche, NICHT das 256-Byte-Dispatch-Raster
//           der I/O-Tabelle in m68krt.c -- MC6845 ($FFFFA000-A001) und CLUT ($FFFFA010-A013)
//           TEILEN sich zwar denselben 256-Byte-Slot, ueberlappen sich aber NICHT byteweise und
//           werden hier absichtlich NICHT als Fehler erkannt, s. m68krt.c g_io_ambiguous-
//           Kommentar). War seit ARBEITSPLAN 5.18 (2026-07-14, busmap-Planungsrunde) als Idee
//           vorgesehen ("Ueberlappungs-Validierung... Fehlermeldung mit BEIDEN Instanznamen +
//           Adressen, Abbruch"), aber nie gebaut -- jetzt noetig, weil useSlot/slot (boardcfg.h)
//           erstmals FREI WAEHLBARE Adressen (0-255) einfuehrt, die versehentlich mit einem
//           fest verdrahteten Geraet (RTC, QUICC, MC6845/CLUT, UART, ...) kollidieren koennen --
//           boardcfg.c kann das beim Parsen nicht wissen (Registry existiert da noch nicht),
//           diese Pruefung laeuft daher NACH allen attach_*-Aufrufen, VOR dem ersten CPU-Zyklus.
//           O(n^2) ueber die Registry (n <= Q9_DEVREG_MAX = 24) -- trivial billig, laeuft nur
//           einmal beim Start.
// Call:     if (q9_board_validate_no_overlap() != 0) return 1;
//────────────────────────────────────────────────────────────────────────────────────────────────
static int q9_board_validate_no_overlap(void)
{
    int n = q9_devreg_count();
    for (int i = 0; i < n; i++) {
        q9_device_t *a = q9_devreg_get(i);
        if (!a || a->size == 0) {
            continue;
        }
        uint32_t a_lo = a->base, a_hi = a->base + a->size - 1u;
        for (int j = i + 1; j < n; j++) {
            q9_device_t *b = q9_devreg_get(j);
            uint32_t b_lo, b_hi;
            if (!b || b->size == 0) {
                continue;
            }
            b_lo = b->base;
            b_hi = b->base + b->size - 1u;
            if (a_lo <= b_hi && b_lo <= a_hi) {
                fprintf(stderr,
                        "q9board: Adressueberlappung -- '%s' ($%08X-$%08X) und '%s' ($%08X-$%08X)\n",
                        a->name, a_lo, a_hi, b->name, b_lo, b_hi);
                return -1;
            }
        }
    }
    return 0;
}

int q9_board_boot(const char *rom_path, const char *cf_path, const char *net_mode,
                  const q9_board_cfg_t *cfg)
{
    static q9_board_t board;                           /* eine Instanz, wie Musashi selbst (5.1) */
    static q9_nic_t nic;                           /* 5.11: QUICC-Ethernet (SCC1)            */
    static q9_mc6845_t crtc;                           /* 5.24: MC6845-CRT-Controller             */
    static q9_framebuf_t fb;                            /* 5.26: VRAM-Geraet                       */
    static q9_i82786_t   gdp;                           /* Intel A82786 Graphics Coprocessor       */
    static q9_ym2151_t   opm;                           /* Yamaha YM2151 FM-Soundchip              */
    static q9_audioout_t audio;                         /* Host-Tonausgabe                         */
    static q9_mixer_t    mixer;                         /* Host-Mischer: YM2151 + VS1053b          */
    static q9_vs1053_t   vsd;                           /* VLSI VS1053b MP3/WAV-Decoder            */
    static q9_lmc1992_t  tone;                          /* Klangregler (LMC1992-Art)               */
    static q9_gf1_t      gus;                           /* Gravis UltraSound GF1 (1 MB DRAM)       */
    static q9_clut_t  clut;                             /* 5.29-Nachtrag: CLUT-Geraet               */
    static q9_videobridge_t videobridge;                /* 5.27: Host-Video-Bridge                  */
    static q9_cf_t    cf_extra[Q9_CFG_MAX_CF];
    static uint32_t   cf_extra_base[Q9_CFG_MAX_CF];
    static int        cf_extra_count;
    q9_vmnet_config_t vmnet_config;
    const q9_vmnet_config_t *vmnet_config_ptr = 0;
    q9_slirp_config_t  slirp_config;
    const q9_slirp_config_t *slirp_config_ptr = 0;
    q9_slirp_hostfwd_t slirp_hostfwd[Q9_MAX_HOSTFWD];
    int                 slirp_hostfwd_count = 0;
    q9_m68krt_t       rt;
    q9_cpu_type_t     cpu_type;
    q9_cpu_backend_t  cpu;                              /* 6.5: reset/execute/set_irq/is_stopped   */
    uint32_t          rom_len = 0;
    int               cf2_used   = 0;
    int               onboard_from_cfg = 0;

    /* 5.19: Vorrang klaeren. ROM: CLI schlaegt Config; ohne beides Fehler (kein Default-ROM,
       das echte Boot-ROM ist proprietaer, s. q9boardrun.h). */
    if ((rom_path == NULL || rom_path[0] == '\0') && cfg && cfg->rom_path[0]) {
        rom_path = cfg->rom_path;
    }
    if (rom_path == NULL || rom_path[0] == '\0') {
        fprintf(stderr, "q9board: kein Boot-ROM angegeben (--rom <rom> oder [board] rom= in der Config)\n");
        return 1;
    }

    /* Netz-Backend: CLI schlaegt Config schlaegt Default (nat, in q9_nic_net_mode). */
    if ((net_mode == NULL || net_mode[0] == '\0') && cfg && cfg->net_mode[0]) {
        net_mode = cfg->net_mode;
    }
    if (cfg) {
        vmnet_config.guest_ip = cfg->vmnet_ip;
        vmnet_config.gateway  = cfg->vmnet_gateway;
        vmnet_config.netmask  = cfg->vmnet_netmask;
        vmnet_config.dhcp_end = cfg->vmnet_dhcp_end;
        vmnet_config_ptr = &vmnet_config;

        /* 5.14: slirp wiederverwendet dieselben vmnet_ip/_gateway/_netmask-Config-Keys (identisches
           Subnetz-Modell, s. boardcfg.h) -- eigener Name (guest_ip statt vmnet_ip) nur, weil
           q9_slirp_config_t bewusst kein vmnet_net.h inkludiert (s. slirp_net.h-Kopfkommentar). */
        slirp_config.guest_ip = cfg->vmnet_ip;
        slirp_config.gateway  = cfg->vmnet_gateway;
        slirp_config.netmask  = cfg->vmnet_netmask;
        slirp_config_ptr    = &slirp_config;
        slirp_hostfwd_count = q9_parse_hostfwd(cfg->net_hostfwd, slirp_hostfwd, Q9_MAX_HOSTFWD);
    }

    if (q9_board_rom_load(rom_path, board_rom, sizeof(board_rom), &rom_len) != Q9_BOARD_OK) {
        fprintf(stderr, "q9board: ROM-Datei '%s' nicht lesbar (fehlt, leer oder > %u KByte)\n",
                rom_path, BOARD_ROM_MAX / 1024u);
        return 1;
    }

    if (cfg && cfg->name[0]) {
        printf("q9board: Board-Config '%s'\r\n", cfg->name);
    }
    if (cfg && cfg->ram_mb) {
        board_ram_bytes = cfg->ram_mb * 1024u * 1024u;
    }
    free(board_ram);
    board_ram = (uint8_t *)calloc(1, board_ram_bytes);
    if (!board_ram) {
        fprintf(stderr, "q9board: %u MByte RAM nicht allozierbar\n", board_ram_bytes / (1024u * 1024u));
        return 1;
    }
    printf("q9board: ROM '%s' geladen (%u Byte), %u MByte RAM — Reset.\r\n",
           rom_path, rom_len, BOARD_RAM_BYTES / (1024u * 1024u));

    q9_board_init(&board, board_rom, rom_len, board_ram, board_ram_bytes);
    cf_extra_count = 0;

    /* 5.19: CF-Images aus der Config verteilen — Onboard-CF (board.cf) und RC2014-Zweitinterface
       (cf2), je Master/Slave. Danach setzt ein explizites --cf immer die Onboard-Master-Einheit
       (CLI schlaegt Config, deckt den bisherigen Ein-Image-Weg ab). */
    if (cfg) {
        for (int i = 0; i < cfg->cf_count; i++) {
            const q9_cfg_cf_t *e = &cfg->cf[i];
            /* 2026-08-14 (5.18-Fortsetzung): q9_cfg_cf_effective_base() beruecksichtigt jetzt
               auch useSlot/slot (boardcfg.h) -- einzige Stelle fuer diese Berechnung, ersetzt
               die bisher hier UND weiter unten (Duplikat-Erkennung) duplizierte Inline-Logik. */
            uint32_t base = q9_cfg_cf_effective_base(e);
            q9_cf_t *iface = 0;
            if (base == Q9_BOARD_CF_BASE) {
                iface = &board.cf;
                onboard_from_cfg = 1;
            } else {
                for (int j = 0; j < cf_extra_count; j++)
                    if (cf_extra_base[j] == base) iface = &cf_extra[j];
                if (!iface && cf_extra_count < Q9_CFG_MAX_CF) {
                    iface = &cf_extra[cf_extra_count];
                    cf_extra_base[cf_extra_count++] = base;
                }
                cf2_used = 1;
            }
            if (!iface) { fprintf(stderr, "q9board: zu viele CF-Bases in Config\n"); return 1; }
            /* Mehrere Descriptoren dürfen dieselbe Hardware und dasselbe Backing-Image
               beschreiben (Partitionen, z.B. e0/e1). Das Interface wird nur einmal bestückt;
               die jeweilige PD_LSNOffs steht im OS-9-Descriptor. */
            int duplicate = 0;
            for (int j = 0; j < i; j++) {
                const q9_cfg_cf_t *p = &cfg->cf[j];
                uint32_t pb = q9_cfg_cf_effective_base(p);
                if (pb == base && p->unit == e->unit && strcmp(p->path, e->path) == 0) {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate) {
                q9_cf_attach(iface, e->unit, e->path, e->format);
                q9_cf_set_start_sector(iface, e->unit, e->start_sector);
            }
            printf("q9board: CF %s/%s <- %s (%s)\r\n",
                   e->bus == Q9_CFG_BUS_RC2014 ? "secondary" : "onboard",
                   e->unit ? "slave" : "master", e->path,
                   e->format == Q9_CF_FMT_PCF ? "pcf" :
                   e->format == Q9_CF_FMT_RBF ? "rbf" : "auto");
        }
    }

    /* CLI --cf: Onboard-Master. Ueberschreibt eine etwaige Config-Onboard-Master-Angabe; ohne
       Config UND ohne --cf bleibt der bisherige Default (board_cf.img), damit Andreas' fertige
       Startzeilen unveraendert funktionieren. */
    if (cf_path && cf_path[0]) {
        q9_board_cf_attach(&board, cf_path);
        printf("q9board: CF onboard/master <- %s (auto)\r\n", cf_path);
    } else if (!onboard_from_cfg) {
        q9_board_cf_attach(&board, BOARD_CF_IMAGE);
    }

    if (cfg && cfg->cpu[0]) {
        printf("q9board: CPU <- %s (Config)\r\n", cfg->cpu);
    }

    fflush(stdout);                                    /* Banner raus, bevor der CPU-Loop beginnt */

    cpu_type = q9_board_resolve_cpu(cfg ? cfg->cpu : "");
    q9_m68krt_init(&rt, board_ram, board_ram_bytes, cpu_type);
    q9_m68krt_get_backend(&rt, &cpu);                  /* 6.5: ab hier nur noch ueber die Vtable  */
    q9_m68krt_attach_board(&board);                    /* ab jetzt laeuft ALLES ueber das Board  */
    if (cf2_used) {
        for (int i = 0; i < cf_extra_count; i++)
            q9_m68krt_attach_cf_at(&cf_extra[i], cf_extra_base[i], "cf-secondary");
    }
    q9_nic_init(&nic, board_ram, board_ram_bytes);
    if (q9_nic_net_mode(&nic, net_mode, vmnet_config_ptr,
                          slirp_config_ptr, slirp_hostfwd, slirp_hostfwd_count) != 0) {
        return 1;
    }
    q9_m68krt_attach_nic(&nic);                    /* 5.11: Ethernet-Fenster $FFFF2000       */
    q9_mc6845_init(&crtc);                              /* 5.24: MC6845, Reset-Zustand = alle 0   */
    q9_m68krt_attach_mc6845(&crtc);                     /* 5.24: CRTC-Fenster $FFFFA000           */
    q9_framebuf_init(&fb, board_vram, sizeof(board_vram), Q9_FRAMEBUF_DEFAULT_SIZE, &crtc);
    q9_m68krt_attach_framebuf(&fb);                     /* 5.26: VRAM-Fenster $FD000000           */
    q9_clut_init(&clut);                                /* 5.29-Nachtrag: CLUT, Identitaets-Graustufe */
    q9_m68krt_attach_clut(&clut);                       /* 5.29-Nachtrag: CLUT-Fenster $FFFFA010  */
    q9_i82786_init(&gdp, board_gdp_vram, sizeof(board_gdp_vram));
    q9_m68krt_attach_i82786(&gdp);                      /* Intel A82786 Fenster $FC000000         */
    {
        /* YM2151 an $FFFFB000, Ton ueber den Lautsprecher des Wirts. Q9_AUDIO=0 schaltet nur die
           Ausgabe ab -- der Chip samt Timer-IRQ laeuft dann stumm weiter. */
        const char *audio_env  = getenv("Q9_AUDIO");
        int         want_audio = !(audio_env && audio_env[0] == '0');
        if (want_audio && q9_audioout_open(&audio, Q9_AUDIOOUT_RATE) != 0)
            fprintf(stderr, "q9board: keine Tonausgabe auf diesem Wirtssystem -- YM2151 laeuft stumm.\r\n");
        q9_mixer_init(&mixer, want_audio ? &audio : NULL);
        q9_ym2151_init(&opm);
        q9_mixer_add(&mixer, q9_ym2151_render, &opm);
        q9_m68krt_attach_ym2151(&opm);                  /* YM2151 Fenster $FFFFB000, IRQ 1        */
        q9_vs1053_init(&vsd);
        q9_mixer_add(&mixer, q9_vs1053_render, &vsd);
        q9_m68krt_attach_vs1053(&vsd);                  /* VS1053b Fenster $FFFF5000, IRQ 1       */
        q9_gf1_init(&gus);
        q9_mixer_add(&mixer, q9_gf1_render, &gus);
        q9_m68krt_attach_gf1(&gus);                     /* GF1 Fenster $FFFF7000, IRQ 1           */
        q9_lmc1992_init(&tone, &mixer);                 /* Quellen 0 YM2151, 1 VS1053b, 2 GF1     */
        q9_m68krt_attach_lmc1992(&tone);                /* Klangregler Fenster $FFFF6000          */
        {
            const char *wav = getenv("Q9_AUDIO_WAV");   /* Mitschnitt der Summe, auch stumm       */
            if (wav && wav[0] && q9_mixer_record(&mixer, wav) != 0)
                fprintf(stderr, "q9board: Q9_AUDIO_WAV %s nicht anlegbar\r\n", wav);
        }
    }

    /* 5.18-Fortsetzung: NACH allen attach_*-Aufrufen, VOR dem ersten CPU-Zyklus -- prueft die
       vollstaendige Registry auf echte Adressueberlappungen (s. Funktionskommentar oben). */
    if (q9_board_validate_no_overlap() != 0) {
        return 1;
    }
    {
        /* Optionaler Port-Override (5.29-Diagnose, Andreas' laufender Terminalserver belegt
           sonst 2001/2000) -- Default bleibt unveraendert 2001/2000, analog Q9_NETTTY_PORT. */
        unsigned vb_tcp_port = Q9_VIDEOBRIDGE_TCP_PORT;
        unsigned vb_udp_port = Q9_VIDEOBRIDGE_UDP_PORT;
        const char *vb_tcp_env = getenv("Q9_VIDEOBRIDGE_TCP_PORT");
        const char *vb_udp_env = getenv("Q9_VIDEOBRIDGE_UDP_PORT");
        if (vb_tcp_env && vb_tcp_env[0]) vb_tcp_port = (unsigned)atoi(vb_tcp_env);
        if (vb_udp_env && vb_udp_env[0]) vb_udp_port = (unsigned)atoi(vb_udp_env);
        if (q9_videobridge_init(&videobridge, &fb, &crtc, &clut, vb_tcp_port, vb_udp_port, "Q9Flux") != 0) {
            fprintf(stderr, "q9board: Q9-Frame-Video-Bridge (TCP %u/UDP %u) konnte nicht gestartet werden -- "
                             "Emulation laeuft trotzdem weiter (rein additiver Host-Dienst).\r\n",
                    vb_tcp_port, vb_udp_port);
        } else {
            q9_videobridge_attach_i82786(&videobridge, &gdp);
        }
    }
    cpu.reset(cpu.ctx);                                 /* Reset-Vektoren kommen aus dem ROM      */
    if (q9_gdbstub_init() != 0)
        fprintf(stderr, "[Q9 GDB] Remote-Debugger konnte nicht gestartet werden; lokale Debugger-Tasten bleiben aktiv\n");

    {
        /* Q9_BOARD_DEBUG=1 in der Umgebung: alle ~3s CPU-Zustand auf stderr (PC/SR/IACK-Zaehler
           + Board-Zustand) — das Werkzeug, mit dem der erste OS-9-Boot durchdebuggt wurde. */
        int      dbg         = getenv("Q9_BOARD_DEBUG") != 0;
        uint32_t last_dbg_ms = q9_hal_ticks_ms();

        for (;;) {
            int      irq;
            uint32_t now_ms;

            if (q9_dbg_break_requested) {
                if (q9_gdbstub_active()) q9_gdbstub_poll(1);
                /* Auch im Haltepunkt-Zustand die Host-Tastatur pollen:
                   q9_hal_con_get() verarbeitet Ctrl-R/Ctrl-T/Ctrl-] und
                   liefert bei leerem, nichtblockierendem Eingang -1. */
                (void)q9_hal_con_get();
                if (q9_dbg_resume_requested) {
                    q9_dbg_resume_requested = 0;
                    q9_dbg_prepare_single_step(); /* bestehende Breakpoint-Instruktion einmal ausfuehren */
                    q9_dbg_break_requested = 0;
                    q9_dbg_break_dumped = 0;
                    q9_dbg_break_hit = 0;
                    q9_dbg_tr_frozen = 0;
                    continue;
                }
                if (q9_dbg_step_requested) {
                    q9_dbg_step_requested = 0;
                    q9_dbg_break_requested = 0;
                    q9_dbg_tr_frozen = 0;
                    q9_dbg_prepare_single_step();
                    cpu.execute(cpu.ctx, 1);
                    q9_dbg_capture_current_snapshot();
                    q9_dbg_tr_frozen = 1;
                    q9_dbg_break_requested = 1;
                    q9_dbg_dump_requested = q9_gdbstub_connected() ? 0 : 1;
                    q9_dbg_break_dumped = 0;
                    continue;
                }
                if (!q9_dbg_break_dumped && !q9_gdbstub_connected()) {
                    q9_dbg_dump_requested = 0;
                    dbg_dump_kernel_globals(&board, cpu_type);
                    q9_dbg_break_dumped = 1;
                }
                q9_hal_sleep_ms(10);
                continue;
            }
            cpu.execute(cpu.ctx, BOARD_SLICE_CYCLES);
            if (q9_gdbstub_active()) q9_gdbstub_poll(0);
            if (q9_dbg_break_requested)
                q9_dbg_capture_current_snapshot();
            q9_hal_con_flush();                             /* 5.7: TX-Rest aus vorherigen Runden   */
            if (q9_dbg_dump_requested) {                    /* Debug-Sondertaste, s. q9boardrun.h     */
                q9_dbg_dump_requested = 0;
                dbg_dump_kernel_globals(&board, cpu_type);
            }
            now_ms = q9_hal_ticks_ms();

            /* 5.17: Hauptschleifen-Poll -- die frueher hier hartkodierten Bloecke (DUART/QUICC/
               Timer je einzeln verdrahtet) sind vollstaendig durch EINE Schleife ueber die
               Geraete-Registry ersetzt: erst poll() (falls vorhanden), danach irq_pending()
               unmittelbar im Anschluss (wichtig fuer den Timer -- s. q9board.c timer_dev_poll/
               timer_dev_irq_pending: der Merker gilt nur fuer GENAU diese Runde).
               WICHTIG fuer die Reihenfolge: cpu.set_irq() (6.5: Vtable-Wrapper um
               q9_m68krt_set_irq()) bildet nur EINE kombinierte Leitung nach (kein Bus mit
               unabhaengigen Level-Leitungen, s. m68krt.c-Kommentar bei
               m68krt_reassert_pending_irq) -- der LETZTE Aufruf in dieser Runde gewinnt. Die
               Registrierungsreihenfolge (m68krt.c: DUART 3, Netz-Terminals 4, QUICC 5, Timer 6 --
               s. Kommentare in q9_m68krt_attach_board/attach_nic) ist deshalb bewusst
               aufsteigend nach IRQ-Level gehalten, damit bei gleichzeitig anstehenden Interrupts
               am Ende dieser Schleife das hoechste Level uebrig bleibt -- genau wie vor 5.17. */
            /* 2026-11-28: nicht mehr "letzter Aufruf gewinnt", sondern einmal das HOECHSTE anstehende
               Level setzen -- i82786 (2) und YM2151 (1, level-held, steht oft an) werden NACH dem
               Timer (6) registriert und haetten dessen Runden-Puls sonst ueberschrieben, wenn die
               CPU ihn nicht sofort annehmen kann (Maske >= 6). Ergebnis wie die bisher geforderte
               aufsteigende Registrierungsreihenfolge, nur unabhaengig von ihr. */
            q9_mixer_poll(&mixer, now_ms);               /* Klang + Chip-Zeit (Timer, Decoder)   */
            irq = 0;
            {
                int i, n = q9_devreg_count();
                int level = 0;
                for (i = 0; i < n; i++) {
                    q9_device_t *d = q9_devreg_get(i);
                    q9_device_poll(d, now_ms);
                    if (q9_device_irq_pending(d)) {
                        if (d->irq_level > level)
                            level = d->irq_level;
                        irq = 1;
                    }
                }
                if (level > 0)
                    cpu.set_irq(cpu.ctx, level);
            }

            q9_videobridge_poll(&videobridge, now_ms);      /* 5.27: nichtblockierend, s. videobridge.h */

            /* 5.9: OS-9 idlet per STOP -- m68k_execute() "verbrennt" dann sofort alle
               angeforderten Takte, ohne etwas zu tun (busy loop, 100% Host-CPU). Ohne anstehenden
               IRQ kann in dieser Zeit nichts passieren, bevor der naechste 10ms-Timer-Tick (oder
               ein DUART-Interrupt) die CPU sowieso weckt -- also kurz schlafen statt sofort
               weiterzudrehen. q9_hal_ticks_ms() bleibt Wanduhr-basiert, die OS-9-Uhr geht also
               nicht falsch. */
            if (!irq && cpu.is_stopped(cpu.ctx)) {
                q9_hal_sleep_ms(1);
            }

            if (dbg && now_ms - last_dbg_ms >= 3000u) {
                uint32_t pc, sr, acks;
                q9_m68krt_debug_state(&pc, &sr, &acks);
                fprintf(stderr, "\n[dbg pc=%08x sr=%04x acks=%u imr=%02x rxfifo=%u rxovf=%u timer=%d]\n",
                        pc, sr, acks, board.uart_imr, board.uart_rx_count,
                        board.uart_rx_overflow, board.timer_active);
                /* 5.15-TCP-Haenger-Diagnose: RXF steigt (ACKs treffen ein), aber qack friert ein
                   -> Level-5-Interrupt wird nicht zugestellt (Emulator). qack steigt weiter, Gast
                   haengt trotzdem -> Bug sitzt im geschlossenen Gast-Treiber. bsy>0 -> RX-Ring lief
                   voll und Frames wurden STILL (ohne sonstiges Log) verworfen. */
                fprintf(stderr, "[nicdiag rxf=%u bsy=%u txb=%u qack=%u rxfull=%d pending=%d scce=%04x sccm=%04x]\n",
                        nic.diag_rxf, nic.diag_bsy, nic.diag_txb,
                        q9_m68krt_nic_acks(), q9_nic_rx_filled(&nic),
                        q9_nic_irq_pending(&nic),
                        q9_nic_read16(&nic, 0xFFFF2000u + 0x1610u),
                        q9_nic_read16(&nic, 0xFFFF2000u + 0x1614u));
                last_dbg_ms = now_ms;
            }
        }
    }
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF q9boardrun.c                                                                          Ver. 2.30
//────────────────────────────────────────────────────────────────────────────────────────────────
