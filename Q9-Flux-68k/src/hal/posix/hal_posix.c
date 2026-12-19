//════════════════════════════════════════════════════════════════════════════════════════════════
// File:   hal_posix.c                                                                     Ver. 1.31
// Owner:  AF
// Desc.:  HAL-Implementierung für den POSIX-Host-Build (macOS/Linux, clang/gcc, termios).
//         Enthält auch den Host: main() treibt den Kernel-Step-Loop.
//
// Call:   build/macos|linux/q9.exe                              (kein Argument -> Configurator)
//         build/macos|linux/q9.exe <config[.q9]> | --rom <rom>   (direkter Boot)
//         build/macos|linux/q9.exe [--selftest]                 (gebaut per "make host")
//
// Edition History
//─────────┬──────┬────────────────────────────────────────────────────────────────────────┬──────
// Date    │ Ver. │ Description                                                            │ By
//─────────┼──────┼────────────────────────────────────────────────────────────────────────┬──────
// 26-07-03│ 1.00 │ 1.10: Konsole (termios raw+nonblocking), Timer, Disk-Image, Selftest    │ CF
// 26-07-10│ 1.10 │ 5.7: TX-Ringpuffer fuer q9_hal_con_put (nicht-blockierendes write()),    │ CF
//         │      │ statt pro Zeichen zu blockieren -- Gegenstueck zum RX-FIFO (q9board.c)     │
// 26-07-10│ 1.11 │ 5.8: Ctrl-]-Host-Escape + DEL->BS-Mapping in q9_hal_con_get()            │ CF
// 26-07-10│ 1.20 │ 5.9: q9_hal_sleep_ms (usleep) fuer die Idle-Drossel                │ CF
// 26-08-22│ 1.30 │ Fuenfunddreissigste Runde (Andreas: "ich wollte eigentlich das man in den   │ Cld
//         │      │ Configurator kommt wenn man den emulator ohne parameter aufruft"): main()    │
//         │      │ ruft ohne Config-Datei/--rom jetzt q9_launcher_run() auf statt nur einer      │
//         │      │ Usage-Meldung -- die ORIGINALE Vision aus Q9FLUX_EDITOR_de.md Abschnitt 1      │
// 26-12-18│ 1.31 │ Linux: _DEFAULT_SOURCE, sonst versteckt glibc usleep unter -std=c11      │ AF
//═════════╧══════╧════════════════════════════════════════════════════════════════════════╧══════

/* glibc hides usleep (and other BSD/POSIX calls) under -std=c11 unless asked for them */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <signal.h>

#include "../q9_hal.h"
#include "../../kernel/q9boardrun.h"
#include "../../kernel/boardcfg.h"
/* Fuenfunddreissigste Runde (2026-08-22, Andreas: "ich wollte eigentlich das man in den
   Configurator kommt wenn man den emulator ohne parameter aufruft") -- die ORIGINALE Vision aus
   Q9FLUX_EDITOR_de.md Abschnitt 1 ("Q9-Flux ohne Argumente gestartet -> interaktiver Launcher
   statt direktem Boot"), bisher nie umgesetzt. Andreas' Architektur-Entscheidung: EIN Binary --
   q9_launcher_run() (leichtgewichtig, kein Musashi/CPU-Kern-Bezug) wird zusaetzlich in dieses
   q9.exe gelinkt (s. Root-Makefile LAUNCHER_SRC), kein separater Sub-Prozess/exec(). */
#include "../../../tools/q9-flux-editor/src/q9_launcher.h"

#define DISK_IMAGE "local_images/q9disk.img"

static FILE *disk = NULL;
static struct termios orig_termios;
static int termios_saved = 0;

/* 5.7: TX-Ringpuffer -- Gegenstueck zum RX-FIFO in q9board.c. q9_hal_con_put() darf den Haupt-Loop
   nie blockieren (sonst friert bei einem langsamen/gestockten Terminal-Leser die GESAMTE Emulation
   ein, s. ARBEITSPLAN 5.7). 256 KiB reichen fuer jeden realistischen Ausgabe-Burst zwischen zwei
   Haupt-Loop-Durchlaeufen bei weitem -- Ueberlauf wird (wie beim RX-FIFO) nur gezaehlt, nicht
   blockierend erzwungen. */
#define TX_BUF_SIZE (256u * 1024u)
static uint8_t tx_buf[TX_BUF_SIZE];
static uint32_t tx_head = 0;
static uint32_t tx_tail = 0;
static uint32_t tx_count = 0;
static uint32_t tx_overflow = 0;
static int tx_nonblock_set = 0;

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: tx_drain_nonblocking
// Desc.:    Schreibt so viel wie moeglich aus dem TX-Ringpuffer nicht-blockierend nach STDOUT.
//           Bricht bei EAGAIN/EWOULDBLOCK (Leser haelt nicht mit) sofort ab -- der Rest bleibt
//           im Puffer und wird beim naechsten Aufruf weiterversucht.
//────────────────────────────────────────────────────────────────────────────────────────────────
static void tx_drain_nonblocking(void)
{
    if (!tx_nonblock_set) {
        fcntl(STDOUT_FILENO, F_SETFL, fcntl(STDOUT_FILENO, F_GETFL, 0) | O_NONBLOCK);
        tx_nonblock_set = 1;
    }
    while (tx_count > 0) {
        uint32_t chunk = (tx_head < tx_tail) ? (tx_tail - tx_head) : (TX_BUF_SIZE - tx_head);
        ssize_t  n;

        if (chunk > tx_count) {
            chunk = tx_count;
        }
        n = write(STDOUT_FILENO, &tx_buf[tx_head], chunk);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;                                    /* Leser blockiert -- Rest bleibt liegen  */
            }
            break;                                        /* anderer Fehler: dieser Durchlauf ist hin */
        }
        if (n == 0) {
            break;
        }
        tx_head   = (tx_head + (uint32_t)n) % TX_BUF_SIZE;
        tx_count -= (uint32_t)n;
    }
}

//╔══════════════════════════════════════════════════════════════════════════════════════════════╗
//║ HAL IMPLEMENTATION                                                                           ║
//╚══════════════════════════════════════════════════════════════════════════════════════════════╝

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: restore_termios
// Desc.:    Stellt die ursprünglichen Terminal-Einstellungen wieder her (atexit-Handler).
//────────────────────────────────────────────────────────────────────────────────────────────────
static void restore_termios(void)
{
    if (termios_saved) {
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
    }
}

static void restore_termios_on_signal(int sig)
{
    restore_termios();
    signal(sig, SIG_DFL);
    raise(sig);
}

void q9_hal_init(void)
{
    struct termios raw;

    if (tcgetattr(STDIN_FILENO, &orig_termios) == 0) {
        termios_saved = 1;
        atexit(restore_termios);
        signal(SIGTERM, restore_termios_on_signal);
        signal(SIGHUP,  restore_termios_on_signal);

        raw = orig_termios;
        raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG | IEXTEN);
                                                           /* kein Zeilenpuffer, kein lokales Echo,
                                                              keine Host-Signale: Ctrl-C/Z/\\ sollen
                                                              als echte Eingaben bei OS-9 ankommen  */
        raw.c_iflag &= (tcflag_t)~(ICRNL | INLCR | IGNCR | IXON | IXOFF | ISTRIP);
                                                           /* 5.2e: transparente Leitung — Enter muss
                                                              als CR (0x0D) durchkommen (OS-9s SCF
                                                              erwartet CR als Zeilenende; ICRNL wuerde
                                                              es zu LF verbiegen), keine LF/CR-Um-
                                                              schreibung, kein Ctrl-S/Q-Abfangen     */
        raw.c_oflag &= (tcflag_t)~OPOST;
        raw.c_cc[VMIN]  = 0;                               /* read() liefert sofort zurueck          */
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    }
    fcntl(STDIN_FILENO, F_SETFL, fcntl(STDIN_FILENO, F_GETFL, 0) | O_NONBLOCK);
}

void q9_hal_con_put(char c)
{
    tx_drain_nonblocking();                               /* zuerst Platz schaffen               */
    if (tx_count >= TX_BUF_SIZE) {
        tx_overflow++;                                    /* Puffer voll -- wie uart_rx_overflow  */
        return;
    }
    tx_buf[tx_tail] = (uint8_t)c;
    tx_tail = (tx_tail + 1u) % TX_BUF_SIZE;
    tx_count++;
    tx_drain_nonblocking();                                /* gleich versuchen loszuwerden         */
}

void q9_hal_con_flush(void)
{
    tx_drain_nonblocking();
}

int q9_hal_con_tx_ready(void)
{
    return tx_count < TX_BUF_SIZE;
}

int q9_hal_con_tx_empty(void)
{
    tx_drain_nonblocking();
    return tx_count == 0;
}

int q9_hal_con_get(void)
{
    unsigned char c;
    static int dump_key_armed = 1;
    ssize_t       n = read(STDIN_FILENO, &c, 1);

    if (n == 1 && c == 0x1d) {                         /* Host-Escape: Ctrl-] beendet den Emulator */
        fputs("\nq9: Host-Escape Ctrl-] — Emulator beendet.\n", stderr);
        exit(0);
    }
    if (n == 1 && c == 0x1e) {                         /* Debug-Sondertaste: Ctrl-^ dumpt          */
        if (dump_key_armed) {
            q9_dbg_dump_requested = 1;                 /* physischen Kernel-Speicher (q9boardrun.c)  */
            dump_key_armed = 0;                        /* gehaltenes/repeatendes Zeichen nur einmal */
        }
        return -1;                                     /* schlucken, nicht an den Gast weiterreichen */
    }
    if (n == 1) {
        dump_key_armed = 1;
    }
    if (n == 1 && c == 0x12) {                         /* Ctrl-R: Breakpoint fortsetzen */
        q9_dbg_resume_requested = 1;
        return -1;
    }
    if (n == 1 && c == 0x14) {                         /* Ctrl-T: einen Instruktionsschritt */
        q9_dbg_step_requested = 1;
        return -1;
    }
    if (n == 1 && c == 0x7f) {
        c = 0x08;                                      /* macOS Backspace (DEL) -> OS-9 BS       */
    }
    return (n == 1) ? c : -1;
}

uint32_t q9_hal_ticks_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

void q9_hal_sleep_ms(uint32_t ms)
{
    usleep((useconds_t)ms * 1000u);
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// Function: disk_open
// Desc.:    Öffnet das Disk-Image lazy (legt es beim ersten Schreibzugriff an).
// Call:     disk_open(1) für Schreibzugriff, disk_open(0) für Lesen
//────────────────────────────────────────────────────────────────────────────────────────────────
static int disk_open(int for_write)
{
    if (disk) {
        return 0;
    }
    disk = fopen(DISK_IMAGE, "r+b");
    if (!disk && for_write) {
        disk = fopen(DISK_IMAGE, "w+b");
    }
    return disk ? 0 : -1;
}

int q9_hal_blk_read(uint32_t lba, void *buf)
{
    if (disk_open(0) != 0) {
        return -1;
    }
    if (fseek(disk, (long)(lba * Q9_BLK_SIZE), SEEK_SET) != 0) {
        return -1;
    }
    return fread(buf, Q9_BLK_SIZE, 1, disk) == 1 ? 0 : -1;
}

int q9_hal_blk_write(uint32_t lba, const void *buf)
{
    if (disk_open(1) != 0) {
        return -1;
    }
    if (fseek(disk, (long)(lba * Q9_BLK_SIZE), SEEK_SET) != 0) {
        return -1;
    }
    return fwrite(buf, Q9_BLK_SIZE, 1, disk) == 1 ? 0 : -1;
}

int q9_hal_time(q9_datetime_t *dt)
{
    time_t     now = time(0);
    struct tm *tm  = localtime(&now);

    if (!tm) {
        return -1;
    }
    dt->year  = (uint16_t)(tm->tm_year + 1900);
    dt->month = (uint8_t)(tm->tm_mon + 1);
    dt->day   = (uint8_t)tm->tm_mday;
    dt->hour  = (uint8_t)tm->tm_hour;
    dt->min   = (uint8_t)tm->tm_min;
    dt->sec   = (uint8_t)tm->tm_sec;
    return 0;
}

const char *q9_hal_target(void)
{
#if defined(__APPLE__)
    return "native-macos";
#else
    return "native-linux";
#endif
}

//╔══════════════════════════════════════════════════════════════════════════════════════════════╗
//║ HOST (main loop)                                                                             ║
//╚══════════════════════════════════════════════════════════════════════════════════════════════╝

//════════════════════════════════════════════════════════════════════════════════════════════════
// Function: main
// Desc.:    5.19: Der ERSTE Parameter OHNE fuehrendes "-" gibt eine Board-Config-Datei an
//           (Extension ".q9" wird angenommen, falls keine da ist, s. boardcfg.h). Darin stehen
//           ROM, Netz-Backend und MEHRERE CF-Images (rbf/pcf) — der Emulator startet dann direkt
//           im Board-Modus. Die bestehenden Optionen bleiben und ueberschreiben die Config:
//           --rom <rom> (statt/zusaetzlich zum ROM aus der Config), --cf <image> (Onboard-CF-
//           Master), --net nat|vmnet|bridge:<ifname> (5.13, Default nat). Fuenfunddreissigste
//           Runde: OHNE Config UND OHNE --rom startet jetzt der interaktive Configurator
//           (q9_launcher_run()) statt einer Usage-Meldung -- waehlt der Nutzer dort "Booten"
//           (Taste B), geht es im selben Prozess direkt weiter, genau wie beim Config-Datei-Weg.
// Call:     q9.exe                                                    (Configurator)
//           q9.exe [<config[.q9]>] [--rom <rom>] [--cf <image>] [--net nat|vmnet|bridge:<if>]
//           q9.exe --q9-info                                          (Auskunft fuer q9emu)
//════════════════════════════════════════════════════════════════════════════════════════════════
int main(int argc, char **argv)
{
    const char *cfg_arg  = NULL;                       /* erster Positionsparameter (ohne '-')   */
    const char *rom_path = NULL;                        /* --rom                                  */
    const char *cf_path  = NULL;                        /* --cf                                   */
    const char *net_mode = NULL;                        /* --net                                  */

    /* --q9-info: maschinenlesbare Auskunft fuer q9emu (Q9SDK DEVTOOLS), vor dem Launcher und
       ohne Terminal: Zeile "q9-info 1", danach je Konfiguration "config <ARCH>/<NAME> <Text>". */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--q9-info") == 0) {
            printf("q9-info 1\nconfig 68K/CB030 CB030 board (68030), board configurations *.q9\n");
            return 0;
        }
    }

    for (int i = 1; i < argc; i++) {
        /* --rom ist die aktuelle Schreibweise; --cb030 bleibt als stilles Alias
           erhalten, damit aeltere Skripte/Testrezepte weiterlaufen. */
        if ((strcmp(argv[i], "--rom") == 0 || strcmp(argv[i], "--cb030") == 0) && i + 1 < argc) {
            rom_path = argv[++i];
        } else if (strcmp(argv[i], "--cf") == 0 && i + 1 < argc) {
            cf_path = argv[++i];
        } else if (strcmp(argv[i], "--net") == 0 && i + 1 < argc) {
            net_mode = argv[++i];
        } else if (argv[i][0] != '-' && cfg_arg == NULL) {
            cfg_arg = argv[i];                         /* 5.19: Board-Config-Datei               */
        }
    }

    /* Fuenfunddreissigste Runde: OHNE jedes Argument (weder Config-Datei noch --rom) -- bisher
       nur eine Usage-Meldung + Abbruch -- startet jetzt der interaktive Configurator (die
       ORIGINALE Vision, s. Includes-Kommentar oben). q9_launcher_run() uebernimmt/gibt das
       Terminal sauber zurueck (eigener Rohmodus via q9_input, unabhaengig von q9_hal_init()
       unten); waehlt der Nutzer "Booten" (Taste B), geht es GENAU wie beim Positionsparameter-
       Weg weiter (cfgp zeigt auf die vom Launcher gefuellte Config). Strg-C/EOF im Launcher
       beendet q9.exe sauber (Exit-Code 0, kein Fehler -- der Nutzer hat sich bewusst gegen einen
       Boot entschieden, das ist kein Fehlerfall). Weiterhin, unveraendert: mit einer Config-Datei
       ODER --rom uebergeben, wird direkt gebootet (kein Launcher dazwischen, Skript-/Testgebrauch
       s. Q9FLUX_EDITOR_de.md Abschnitt 6 "Autostart"). */
    if (cfg_arg == NULL && rom_path == NULL) {
        q9_board_cfg_t cfg;
        if (!q9_launcher_run(&cfg)) {
            return 0;
        }
        q9_hal_init();                                 /* termios raw — die UART braucht das     */
        return q9_board_boot(NULL, NULL, NULL, &cfg);
    }

    {
        q9_board_cfg_t  cfg;
        q9_board_cfg_t *cfgp = NULL;

        q9_board_cfg_default(&cfg);
        if (cfg_arg != NULL) {
            char path[Q9_CFG_PATH_MAX];
            char err[256];
            q9_board_cfg_resolve_path(cfg_arg, path, sizeof(path));
            if (q9_board_cfg_load(&cfg, path, err, sizeof(err)) != 0) {
                fprintf(stderr, "q9board: %s\n", err);
                return 1;
            }
            cfgp = &cfg;
        }
        q9_hal_init();                                 /* termios raw — die UART braucht das     */
        return q9_board_boot(rom_path, cf_path, net_mode, cfgp);
    }
}

//────────────────────────────────────────────────────────────────────────────────────────────────
// EOF hal_posix.c                                                                         Ver. 1.30
//────────────────────────────────────────────────────────────────────────────────────────────────
