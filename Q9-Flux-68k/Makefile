#═════════════════════════════════════════════════════════════════════════════════════════════════
# File:   Makefile                                                                        Ver. 4.53
# Owner:  AF
# Desc.:  Q9-Flux Build-System (68030-Emulator fuer echtes OS-9/68k, seit 6.5/6.8 mit RISC-V32-
#         Bring-up-Vorbereitung).
#         Targets: host (Wirtssystem-Build, gcc/w64devkit oder clang/gcc), test, build TARGET=...,
#         clean.
#
# Call:   make host | make test | make test-cf-sector | make clean   (make native = Alias)
#         make build TARGET=m68k|riscv32|x86_32   (Default m68k, 6.8)
#
# Edition History
#─────────┬──────┬─────────────────────────────────────────────────────────────────────────┬──────
# Date    │ Ver. │ Description                                                             │ By
#─────────┼──────┼─────────────────────────────────────────────────────────────────────────┼──────
# 26-07-02│ 1.00 │ Initiale Version: native + wasm + test                                  │ CF
# ... (fruehere Historie siehe docs/PROJECT_VISION_ARCHIV.md und Git-Historie)             │
# 26-07-31│ 3.00 │ Eigener Mini-Kernel + wasm3 + Browser-Frontend nach Q9RESUME-Kernel      │ CF
#         │      │ ausgelagert (unbenutzt seit 26-07-04) -- native baut jetzt ausschliesslich │
#         │      │ den OS-9/68k-Emulator, kein wasm-Target mehr                 │
# 26-08-06│ 3.10 │ Nativer Windows-Build (Winsock2 statt BSD-Sockets in m68krt.c/           │ AF
#         │      │ videobridge.c, s. src/kernel/q9_sockcompat.h) -- -lws2_32 unter Windows   │
# 26-08-06│ 3.20 │ PLATFORM_DIR: build/native/ war fuer alle drei OS gleich benannt -- baut  │ AF
#         │      │ man denselben Checkout auf mehreren Plattformen, ueberschrieben sich die  │
#         │      │ Artefakte. Jetzt build/windows|macos|linux/ (Kommando bleibt "make native")│
# 26-08-07│ 3.30 │ 5.14: slirp-Backend (--net slirp) -- Windows gegen third_party/slirp/      │ AF
#         │      │ windows/ (vendorte libslirp+glib2, kein Paketmanager noetig), macOS/Linux  │
#         │      │ gegen System-libslirp per pkg-config; DLLs werden nach dem Link neben      │
#         │      │ q9.exe kopiert                                                             │
# 26-08-11│ 3.40 │ 6.6: Geraete (mc6845/clut/framebuf/nic/videobridge/slirp_net/vmnet_net/  │ AF
#         │      │ bpf_net) von src/kernel/ nach src/devices/<name>/ verschoben (je ein         │
#         │      │ Unterordner pro Modul, Mehrarchitektur-Vorbereitung); q9board.c/m68krt.c/   │
#         │      │ q9boardrun.c/devreg.c/boardcfg.c bleiben bewusst in src/kernel/ (Bus/CPU-    │
#         │      │ Wrapper/Framework, keine eigenstaendigen Geraete)                            │
# 26-08-13│ 3.50 │ 6.8: TARGET=m68k\|riscv32\|x86_32-Variable + "make build"-Dispatch. Default   │ Cld
#         │      │ m68k=make host (unveraendert). riscv32=test-rvboard+test-rvtimer+           │
#         │      │ test-rvextirq (Rauchtest ohne Fetch-Vorlauf); test-riscv/test-rvnuttx        │
#         │      │ bleiben bewusst separat (brauchen vorheriges Fetch-Skript). x86_32 meldet    │
#         │      │ sauber "noch nicht implementiert". KEIN common/+<arch>/-Umbau, KEINE          │
#         │      │ build/<platform>/<target>/-Verschachtelung (6.2-Klaerung: noch offen)         │
# 26-08-14│ 3.60 │ Nachtrag (Versionskopf war seit 3.50 nicht mehr erhoeht worden, obwohl        │ Cld
#         │      │ vier neue Testziele dazukamen): test-devschema, test-io-dispatch, test-ansi   │
#         │      │ (alle 6.7/5.18-Fortsetzung + Editor-Grundstein) und jetzt test-useslot        │
#         │      │ (5.18-Fortsetzung useSlot/slot) -- alle Teil von "make test"                  │
# 26-08-16│ 3.70 │ test-screenbuf dazu (q9_screenbuf.h/.c, Bildschirmpuffer fuer den modalen     │ Cld
#         │      │ Config-Auswahl-Dialog, Q9FLUX_EDITOR_de.md Abschnitt 2)                       │
# 26-08-16│ 3.80 │ test-widgets dazu (q9_widgets.h/.c, draw_frame -- erster UI-Baustein)         │ Cld
# 26-08-16│ 3.90 │ test-procspawn dazu (q9_procspawn.h/.c, fork/exec/wait fuer den "Start"-      │ Cld
#         │      │ Button, echter End-to-End-Test mit q9.exe verifiziert, nicht nur Selbsttest)  │
# 26-08-16│ 4.00 │ test-input dazu (q9_input.h/.c, Tastatur-Rohmodus + Pfeiltasten/Enter/Escape/  │ Cld
#         │      │ Strg-C -- letzter Grundbaustein des Editor-Plans, per expect/pty end-to-end    │
#         │      │ verifiziert)                                                                   │
# 26-08-16│ 4.10 │ test-listview dazu (q9_listview.h/.c, scrollbare Listenansicht inkl.           │ Cld
#         │      │ Scrollbalken)                                                                  │
# 26-08-17│ 4.20 │ test-filelist dazu (q9_filelist.h/.c, Verzeichnis-Scan mit Name/Datum/Groesse   │ Cld
#         │      │ -- Grundlage fuer den Datei-Auswahl-Dialog)                                    │
# 26-08-17│ 4.30 │ test-filedialog dazu (q9_filedialog.h/.c, modaler Datei-Auswahl-Dialog -- task  │ Cld
#         │      │ #20, komponiert filelist+listview+screenbuf)                                   │
# 26-08-18│ 4.40 │ NACHTRAG (Versionsbump beim Original-Commit vergessen): EOF-Fusszeile war noch  │ Cld
#         │      │ auf 3.60 stehen geblieben, jetzt nachgezogen. test-boardcfg-save dazu            │
#         │      │ (q9_board_cfg_save() in boardcfg.h/.c -- Q9FLUX_EDITOR_de.md 4.7, Andreas:       │
#         │      │ "Speichern-Funktion")                                                            │
# 26-11-28│ 4.50 │ Host-Tonausgabe (src/devices/audioout, AudioToolbox unter macOS) und          │ Ada
#         │      │ Hoertest test-audio-tone (nicht Teil von "make test"); YM2151-Soundchip      │
#         │      │ (src/devices/ym2151 + Q9-Flux-Devices/ym2151) in q9.exe, test-ym2151 (in      │
#         │      │ "test"), Hoerdemo demo-ym2151; VS1053b-Decoder (src/devices/vs1053 +         │
#         │      │ Q9-Flux-Devices/vs1053, minimp3 als eigenes -w-Objekt), Host-Mischer          │
#         │      │ (mixer.c), test-vs1053 (in "test"); Klangregler LMC1992 (src/devices/lmc1992 │
#         │      │ + Q9-Flux-Devices/lmc1992), test-lmc1992 (in "test"); Gravis UltraSound GF1 │
#         │      │ (src/devices/gf1 + Q9-Flux-Devices/gf1), test-gf1 (in "test")                 │
# 26-11-29│ 4.51 │ VS1053b spielt FLAC: Q9-Flux-Devices/vs1053/src/flacdec.c ueberall neben     │ Ada
#         │      │ vs1053.c                                                                     │
# 26-12-06│ 4.52 │ test-fpu (in "test"): FMOVEM-Hosttest test/22_test_fpu_fmovem.c        │ cla
# 26-12-18│ 4.53 │ Linux: -lm (Musashi/FPU brauchen libm), -D_DEFAULT_SOURCE (glibc)     │ AF
#═════════╧══════╧═════════════════════════════════════════════════════════════════════════╧══════

CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -O2
PYTHON  = $(shell command -v python3 2>/dev/null || command -v python)

BUILD   = build
HDRS    = src/hal/q9_hal.h

# PLATFORM/PLATFORM_DIR: baut man denselben Checkout (z.B. ueber eine Netzwerkfreigabe)
# abwechselnd unter Windows/macOS/Linux, ueberschreiben sich die Objektdateien/Binaries, wenn
# alle drei denselben Pfad build/native/* benutzen. Jede Plattform bekommt daher ihren eigenen
# Unterordner (build/windows/, build/macos/, build/linux/); das Kommando bleibt ueberall
# "make native" ("baue fuer die Maschine, auf der ich gerade bin" -- die uebliche Bedeutung von
# "native" in Build-Systemen, in Abgrenzung zu Cross-Compile-Targets).
ifeq ($(OS),Windows_NT)
    PLATFORM = windows
else
    UNAME_S  = $(shell uname -s 2>/dev/null)
    ifeq ($(UNAME_S),Darwin)
        PLATFORM = macos
    else
        PLATFORM = linux
    endif
endif
PLATFORM_DIR = $(PLATFORM)

# Host-HAL nach Wirtssystem waehlen: Windows (w64devkit setzt $OS=Windows_NT) = conio,
# alles andere (macOS/Linux) = POSIX/termios.
# "Host" statt "native" (2026-08-12): wir bauen fuer mindestens drei Wirtssysteme UND
# mindestens drei Zielarchitekturen -- "nativ" laesst offen, welches von beiden gemeint ist.
# Host = die Maschine, auf der der Emulator laeuft; Target = die Architektur, die er emuliert.
# Windows-Build: unter Windows brauchen die Netz-Terminals (m68krt.c) und die Video-Bridge (videobridge.c)
# Winsock2 statt BSD-Sockets (s. src/kernel/q9_sockcompat.h) -- -lws2_32 fuer WSAStartup/socket/...
ifeq ($(PLATFORM),windows)
    HOST_HAL_SRC = src/hal/windows/hal_windows.c
    HOST_EXTRA_LIBS = -lws2_32 -lwinmm
else
    # compat_clock.c: clock_gettime-Ersatz fuer macOS < 10.12 (sonst leer, s. Datei)
    HOST_HAL_SRC = src/hal/posix/hal_posix.c src/hal/posix/compat_clock.c
    # Linux: libm extra (cos/sin of the FPU emulation); macOS takes it from libSystem
    HOST_EXTRA_LIBS = -lm
endif
ifeq ($(PLATFORM),linux)
    # glibc hides POSIX/BSD calls (sigaction, usleep, realpath, clock_gettime ...) under -std=c99
    CFLAGS += -D_DEFAULT_SOURCE
endif

# 5.1: eingebettete Musashi-68000-Emulation (third_party/musashi, Entscheidung E12). Musashi hat
# einen Zweistufen-Build: m68kmake (selbst ein kleines Host-Tool) liest m68k_in.c (518
# handgeschriebene Opcode-Primitive) und generiert daraus m68kops.c/.h (1967 Opcode-Handler) --
# reine Build-Artefakte, landen unter $(MUSASHI_GEN) und werden nicht versioniert. M68KRT_SRC ist
# Q9-eigener Code (volle CFLAGS); MUSASHI_SRC ist unveraendert vendorter Fremdcode + generierter
# Code, uebersetzt mit eigenen, laxeren Flags.
M68KRT_SRC   = src/kernel/m68krt.c
M68KRT_HDR   = src/kernel/m68krt.h
MUSASHI_DIR  = third_party/musashi
MUSASHI_GEN  = $(BUILD)/$(PLATFORM_DIR)/musashi_gen
MUSASHI_MAKE = $(BUILD)/$(PLATFORM_DIR)/m68kmake
# 2026-10-16 (Q9-KERNEL Arbeitsplan C2, F$DExec): das Trace-Bit (SR bit 15) muss wirken, sonst gibt es keinen Einzelschritt und
# F$DFork/F$DExec/F$DExit sind live nicht pruefbar. Der Schalter steht hier statt in dem vendorten m68kconf.h (dort #ifndef).
MUSASHI_CFLAGS = -std=c99 -O2 -DM68K_EMULATE_TRACE=M68K_OPT_ON -I$(MUSASHI_DIR) -I$(MUSASHI_GEN)
# m68kcpu.c bindet m68kfpu.c bereits selbst per #include ein (Musashi-eigenes Muster, s.
# third_party/musashi/m68kcpu.c Zeile 51) -- m68kfpu.c darf deshalb NICHT separat uebersetzt
# werden, sonst doppelte Symbole (m68040_fpu_op0/op1) beim Linken.
MUSASHI_OBJS = $(BUILD)/$(PLATFORM_DIR)/musashi_m68kcpu.o $(BUILD)/$(PLATFORM_DIR)/musashi_softfloat.o \
               $(BUILD)/$(PLATFORM_DIR)/musashi_m68kops.o

$(MUSASHI_MAKE): $(MUSASHI_DIR)/m68kmake.c
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) -std=c99 -O2 -o $@ $<

$(MUSASHI_GEN)/m68kops.c $(MUSASHI_GEN)/m68kops.h: $(MUSASHI_MAKE) $(MUSASHI_DIR)/m68k_in.c
	@mkdir -p $(MUSASHI_GEN)
	$(MUSASHI_MAKE) $(MUSASHI_GEN)/ $(MUSASHI_DIR)/m68k_in.c

$(BUILD)/$(PLATFORM_DIR)/musashi_m68kcpu.o: $(MUSASHI_DIR)/m68kcpu.c $(MUSASHI_DIR)/m68kfpu.c \
                                   $(MUSASHI_DIR)/m68kmmu.h $(MUSASHI_DIR)/m68kcpu.h $(MUSASHI_GEN)/m68kops.h
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(MUSASHI_CFLAGS) -c $< -o $@

$(BUILD)/$(PLATFORM_DIR)/musashi_softfloat.o: $(MUSASHI_DIR)/softfloat/softfloat.c
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(MUSASHI_CFLAGS) -c $< -o $@

$(BUILD)/$(PLATFORM_DIR)/musashi_m68kops.o: $(MUSASHI_GEN)/m68kops.c $(MUSASHI_DIR)/m68kcpu.h $(MUSASHI_DIR)/m68k.h $(MUSASHI_DIR)/m68kconf.h
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(MUSASHI_CFLAGS) -c $< -o $@

# 2026-09-25: Q9-OS/Q9-DHF-68k's echtes 68k-Treibermodul (dhfdrv_68k.a, per psect gebauter
# Modulkopf, s. dortige STATUS.md) -- Quelle liegt versioniert im Geschwister-Repo Q9-OS, wird HIER
# frisch per qr68k/ql68k assembliert+gelinkt (nur test-dhf-driver braucht das fertige .mod, nicht
# Teil des normalen "make host"). Q9-QCC und Q9-OS liegen als Geschwister unter
# SRC/SYSTEM; Pfade relativ zum Repo statt an einen einzelnen Mountpunkt gebunden.
QR68K      = $(abspath ../../Q9-QCC/Q9-BACKEND-68K/q9-qr68k/build/qr68k)
QL68K      = $(abspath ../../Q9-QCC/Q9-BACKEND-68K/q9-ql68k/build/ql68k)
DHFDRV_SRC = ../../Q9-OS/Q9-DHF-68k/driver/dhfdrv_68k.a
DHFDRV_MOD = ../../Q9-OS/Q9-DHF-68k/driver/dhfdrv_68k.mod

# dhfdrv_68k.a schreibt "use q9defs.d" in der nackten Form (wie q9_cstart.a, s. Q9-QCC/runtime/
# os9/), die qr68 nur relativ zum eigenen Arbeitsverzeichnis sucht (-u= wirkt nur bei "use
# <datei>" in spitzen Klammern) -- deshalb hier bewusst MIT cd in dieses Verzeichnis aufgerufen,
# alle Pfade daher absolut.
QR68K_DEFS_DIR = $(abspath ../../Q9-QCC/runtime/os9)

$(DHFDRV_MOD): $(DHFDRV_SRC)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	cd $(QR68K_DEFS_DIR) && $(QR68K) $(CURDIR)/$(DHFDRV_SRC) -o=$(CURDIR)/$(BUILD)/$(PLATFORM_DIR)/dhfdrv_68k.r
	$(QL68K) $(BUILD)/$(PLATFORM_DIR)/dhfdrv_68k.r -O=$@

# 2026-08-21 (Hardware-Vereinheitlichung): alle q9_devdesc_t-Definitionen (devdesc.c's Registry
# g_devdesc_registry[] referenziert JEDEN Eintrag unbedingt, s. dortiger Kommentar) -- jeder
# Aufrufer von devdesc.c braucht deshalb ALLE hier gelisteten Dateien im Link, nicht nur devdesc.c
# selbst. Eigene Variable statt Wiederholung an jeder Aufrufstelle (Root-Binary + mehrere
# Testziele + Editor-Makefile) -- ein neuer Typ traegt sich hier EINMAL ein. devreg.c gehoert seit
# nettty dazu (q9_nettty_attach() ruft q9_devreg_add() selbst auf, s. nettty.c) -- deshalb NICHT
# mehr zusaetzlich explizit in BOARD_SRC unten (sonst doppelt kompiliert/gelinkt).
DEVDESC_SRC = src/kernel/devdesc.c src/kernel/devschema.c src/kernel/devreg.c \
              src/devices/cf/cf.c src/devices/nic/q9nic.c src/devices/mc6845/mc6845.c \
              src/devices/framebuf/framebuf.c src/devices/clut/clut.c \
              src/devices/duart68681/duart68681.c src/devices/rtc72421/rtc72421.c \
              src/devices/timer_irq/timer_irq.c src/devices/nettty/nettty.c \
              src/devices/remap/remap.c src/devices/dhf/q9_dhf.c src/devices/dhf/dhf_emu_device.c ../Q9-Flux-Devices/DHF/src/dhf_host_fs.c src/devices/dhf/dhf_socket_client.c \
              src/devices/i82786/q9_i82786.c ../Q9-Flux-Devices/i82786/src/i82786.c ../Q9-Flux-Devices/i82786/src/i82786_dp.c ../Q9-Flux-Devices/i82786/src/i82786_gp.c \
              src/devices/ym2151/q9_ym2151.c ../Q9-Flux-Devices/ym2151/src/ym2151.c src/devices/audioout/audioout.c \
              src/devices/audioout/mixer.c src/devices/vs1053/q9_vs1053.c ../Q9-Flux-Devices/vs1053/src/vs1053.c ../Q9-Flux-Devices/vs1053/src/flacdec.c \
              src/devices/lmc1992/q9_lmc1992.c ../Q9-Flux-Devices/lmc1992/src/lmc1992.c \
              src/devices/gf1/q9_gf1.c ../Q9-Flux-Devices/gf1/src/gf1.c

# minimp3 (MP3-Decoder des VS1053b, vendort unter Q9-Flux-Devices/vs1053/third_party, CC0): eigenes
# Objekt mit abgeschalteten Warnungen wie Musashi -- Fremdcode. Jedes Ziel mit $(DEVDESC_SRC) linkt
# $(DEVDESC_OBJS) mit.
MINIMP3_OBJ  = $(BUILD)/$(PLATFORM_DIR)/minimp3_impl.o
DEVDESC_OBJS = $(MINIMP3_OBJ)

$(MINIMP3_OBJ): ../Q9-Flux-Devices/vs1053/src/minimp3_impl.c ../Q9-Flux-Devices/vs1053/third_party/minimp3/minimp3.h
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) -std=c99 -O2 -w -c $< -o $@

# 5.2a: Board-Speicherlogik (RAM/ROM/Remap, docs/BOARD.md) -- Q9-eigener Code, volle CFLAGS
# wie M68KRT_SRC.
BOARD_SRC = src/kernel/q9board.c src/kernel/q9boardrun.c src/kernel/q9gdbstub.c src/kernel/q9symbol.c src/kernel/q9line.c src/kernel/boardcfg.c \
            $(DEVDESC_SRC) \
            src/devices/videobridge/videobridge.c
BOARD_HDR = src/kernel/q9board.h src/kernel/q9boardrun.h src/kernel/q9gdbstub.h src/kernel/q9symbol.h src/kernel/q9line.h src/kernel/devreg.h src/kernel/boardcfg.h \
            src/devices/cf/cf.h \
            src/devices/nic/q9nic.h src/devices/mc6845/mc6845.h src/devices/framebuf/framebuf.h \
            src/devices/clut/clut.h src/devices/videobridge/videobridge.h \
            src/devices/duart68681/duart68681.h src/devices/rtc72421/rtc72421.h \
            src/devices/timer_irq/timer_irq.h src/devices/nettty/nettty.h \
            src/devices/remap/remap.h src/devices/dhf/q9_dhf.h \
            ../Q9-Flux-Devices/DHF/include/dhf_host_fs.h ../Q9-Flux-Devices/DHF/include/dhf_proto.h ../Q9-Flux-Devices/DHF/include/dhf_shared.h \
            src/devices/i82786/q9_i82786.h ../Q9-Flux-Devices/i82786/src/i82786.h ../Q9-Flux-Devices/i82786/src/i82786_regs.h \
            src/devices/ym2151/q9_ym2151.h ../Q9-Flux-Devices/ym2151/src/ym2151.h ../Q9-Flux-Devices/ym2151/src/ym2151_tables.h \
            src/devices/audioout/audioout.h src/devices/audioout/mixer.h \
            src/devices/vs1053/q9_vs1053.h ../Q9-Flux-Devices/vs1053/src/vs1053.h ../Q9-Flux-Devices/vs1053/src/flacdec.h \
            src/devices/lmc1992/q9_lmc1992.h ../Q9-Flux-Devices/lmc1992/src/lmc1992.h \
            src/devices/gf1/q9_gf1.h ../Q9-Flux-Devices/gf1/src/gf1.h

# Fuenfunddreissigste Runde (2026-08-22, Andreas: "ich wollte eigentlich das man in den
# Configurator kommt wenn man den emulator ohne parameter aufruft"): der interaktive Launcher/
# Config-Editor (bisher nur tools/q9-flux-editor/demo/integration_demo.c, ein eigenstaendiges,
# separates Tool) wird zusaetzlich in q9.exe SELBST gelinkt -- Andreas' Architektur-Entscheidung
# (per AskUserQuestion): EIN Binary statt zwei sich gegenseitig exec()ende Programme. Alle Module
# hier sind bewusst leichtgewichtig (reines C99, kein Musashi/CPU-Kern noetig) -- q9_launcher.c
# selbst lebt weiterhin unter tools/q9-flux-editor/src/ (dort auch vom eigenstaendigen Demo-Tool
# genutzt, s. dortiges Makefile) statt dupliziert zu werden.
LAUNCHER_SRC = tools/q9-flux-editor/src/q9_launcher.c tools/q9-flux-editor/src/q9_ansi.c \
               tools/q9-flux-editor/src/q9_screenbuf.c tools/q9-flux-editor/src/q9_widgets.c \
               tools/q9-flux-editor/src/q9_listview.c tools/q9-flux-editor/src/q9_input.c \
               tools/q9-flux-editor/src/q9_filelist.c tools/q9-flux-editor/src/q9_filedialog.c
LAUNCHER_HDR = tools/q9-flux-editor/src/q9_launcher.h tools/q9-flux-editor/src/q9_ansi.h \
               tools/q9-flux-editor/src/q9_screenbuf.h tools/q9-flux-editor/src/q9_widgets.h \
               tools/q9-flux-editor/src/q9_listview.h tools/q9-flux-editor/src/q9_input.h \
               tools/q9-flux-editor/src/q9_filelist.h tools/q9-flux-editor/src/q9_filedialog.h

# 5.12: vmnet-Ethernet-Backend (--net vmnet), nur macOS: vmnet.framework + Dispatch/Blocks.
# 5.13: bridge-Ethernet-Backend (--net bridge:<ifname>), nur macOS: BPF (/dev/bpf*), kein Framework
# noetig (reines POSIX/ioctl). Auf anderen Plattformen bleiben beide Defines ungesetzt und die
# jeweilige --net-Option meldet sich sauber ab.
ifeq ($(shell uname -s 2>/dev/null),Darwin)
    BOARD_NET_SRC   = src/devices/net/vmnet_net.c src/devices/net/bpf_net.c
    BOARD_NET_HDR   = src/devices/net/vmnet_net.h src/devices/net/bpf_net.h
    BOARD_NET_FLAGS = -DQ9_HAVE_VMNET -DQ9_HAVE_BPF
    BOARD_NET_LIBS  = -framework vmnet
endif

# Optionaler Host-Disassembler fuer den Emulator-Debugger. Ohne Capstone bleibt der sichere
# eingebaute Teildecoder aktiv; kein Zielsystem muss diese Bibliothek zwingend installieren.
CAPSTONE_FLAGS =
CAPSTONE_LIBS =
ifeq ($(shell pkg-config --exists capstone 2>/dev/null && echo yes),yes)
    CAPSTONE_FLAGS = -DQ9_HAVE_CAPSTONE $(shell pkg-config --cflags capstone)
    CAPSTONE_LIBS  = $(shell pkg-config --libs capstone)
endif

# 5.14: slirp-Backend (--net slirp), PLATTFORMUEBERGREIFEND (anders als vmnet/bridge oben) -- unter
# Windows gegen die vendorten Dateien in third_party/slirp/windows/ (s. dortige Q9_VENDOR.md: kein
# Paketmanager noetig, w64devkit allein reicht), unter macOS/Linux gegen ein System-libslirp per
# pkg-config (brew install libslirp / apt install libslirp-dev). Fehlt beides, bleibt Q9_HAVE_SLIRP
# ungesetzt und "--net slirp" meldet sich beim Start sauber ab (s. q9nic.c).
# slirp_net.c bindet <slirp/libslirp.h> unbedingt ein und wird deshalb nur uebersetzt, wenn libslirp
# gefunden wurde (sonst bricht der Build ab, statt "--net slirp" sauber abzumelden).
SLIRP_SRC =
SLIRP_HDR =
ifeq ($(PLATFORM),windows)
    ifneq ($(wildcard third_party/slirp/windows/include/slirp/libslirp.h),)
        SLIRP_SRC      = src/devices/net/slirp_net.c
        SLIRP_HDR      = src/devices/net/slirp_net.h
        SLIRP_VENDOR   = third_party/slirp/windows
        SLIRP_FLAGS    = -DQ9_HAVE_SLIRP -I$(SLIRP_VENDOR)/include \
                         -I$(SLIRP_VENDOR)/include/glib-2.0 -I$(SLIRP_VENDOR)/lib/glib-2.0/include
        SLIRP_LIBS     = -L$(SLIRP_VENDOR)/lib -lslirp -lglib-2.0
        SLIRP_RUNTIME_DLLS = $(wildcard $(SLIRP_VENDOR)/bin/*.dll)
    endif
else
    ifeq ($(shell pkg-config --exists slirp 2>/dev/null && echo yes),yes)
        # 26-08-10: Homebrews libslirp.pc liefert nur "-I<includedir>/slirp" (fuer #include
        # <libslirp.h>), unser slirp_net.c schreibt aber #include <slirp/libslirp.h> -- deshalb
        # zusaetzlich den PARENT-Include-Pfad (<includedir> selbst) mitgeben, damit beide
        # Schreibweisen funktionieren, ohne slirp_net.c anzufassen (Debian/Fedora-libslirp-Pakete
        # liefern ueblicherweise direkt "-I<includedir>" und brauchen diesen Zusatz nicht, schadet
        # dort aber auch nicht).
        SLIRP_SRC   = src/devices/net/slirp_net.c
        SLIRP_HDR   = src/devices/net/slirp_net.h
        SLIRP_FLAGS = -DQ9_HAVE_SLIRP $(shell pkg-config --cflags slirp) \
                      -I$(shell pkg-config --variable=includedir slirp)
        SLIRP_LIBS  = $(shell pkg-config --libs slirp)
    endif
endif

# Host-Tonausgabe (src/devices/audioout, Sound-Emulation Stufe 1): macOS ueber AudioToolbox
# (AudioQueue, gehoert zum System, keine Zusatzbibliothek). Auf anderen Wirtssystemen bleibt
# Q9_HAVE_COREAUDIO ungesetzt, q9_audioout_open() meldet -1 und es gibt keinen Ton.
AUDIO_SRC = src/devices/audioout/audioout.c
AUDIO_HDR = src/devices/audioout/audioout.h
ifeq ($(shell uname -s 2>/dev/null),Darwin)
    AUDIO_FLAGS = -DQ9_HAVE_COREAUDIO
    AUDIO_LIBS  = -framework AudioToolbox
endif

#───────────────────────────────────────────────────────────────────────────────────────────────
# host tools: portable C utilities (can later share their image-format core with Q9)
#───────────────────────────────────────────────────────────────────────────────────────────────
q9fat: $(BUILD)/tools/q9fat

$(BUILD)/tools/q9fat: tools/q9fat.c
	@mkdir -p $(BUILD)/tools
	$(CC) $(CFLAGS) $< -o $@

#───────────────────────────────────────────────────────────────────────────────────────────────
# host: Build fuer das Wirtssystem, auf dem gerade gebaut wird (Windows w64devkit oder
# macOS/Linux, HAL wird automatisch gewaehlt) -- landet unter build/windows|macos|linux/.
# "native" bleibt als stiller Alias erhalten, damit bestehende Skripte und Gewohnheiten
# weiterlaufen.
#───────────────────────────────────────────────────────────────────────────────────────────────
host native: $(BUILD)/$(PLATFORM_DIR)/q9.exe
	@echo "-> $(BUILD)/$(PLATFORM_DIR)/q9.exe"

$(BUILD)/$(PLATFORM_DIR)/q9.exe: $(M68KRT_SRC) $(M68KRT_HDR) \
                        $(BOARD_SRC) $(BOARD_HDR) $(BOARD_NET_SRC) $(BOARD_NET_HDR) \
                        $(SLIRP_SRC) $(SLIRP_HDR) $(LAUNCHER_SRC) $(LAUNCHER_HDR) \
                        $(HOST_HAL_SRC) $(HDRS) $(MUSASHI_OBJS) $(DEVDESC_OBJS)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -DQ9_HAVE_M68K $(BOARD_NET_FLAGS) $(SLIRP_FLAGS) $(AUDIO_FLAGS) -I$(MUSASHI_DIR) $(CAPSTONE_FLAGS) \
	    $(M68KRT_SRC) $(BOARD_SRC) $(BOARD_NET_SRC) $(SLIRP_SRC) $(LAUNCHER_SRC) $(HOST_HAL_SRC) \
	    $(MUSASHI_OBJS) $(DEVDESC_OBJS) $(BOARD_NET_LIBS) $(SLIRP_LIBS) $(CAPSTONE_LIBS) $(AUDIO_LIBS) $(HOST_EXTRA_LIBS) -o $@
ifneq ($(SLIRP_RUNTIME_DLLS),)
	@cp $(SLIRP_RUNTIME_DLLS) $(BUILD)/$(PLATFORM_DIR)/
endif

#───────────────────────────────────────────────────────────────────────────────────────────────
# test / clean
#───────────────────────────────────────────────────────────────────────────────────────────────
test: test-pmmu test-fpu test-gdbstub test-symbols test-cf-sector test-devschema test-devdesc test-io-dispatch test-ansi test-screenbuf test-widgets test-procspawn test-input test-listview test-filelist test-filedialog test-useslot test-boardcfg-save test-ym2151 test-vs1053 test-lmc1992 test-gf1 test-dhf test-dhf-driver

# Isolierter 68030-PMMU-Hosttest: keine Board-Geraete oder OS-Images.
test-pmmu: $(MUSASHI_OBJS)
	$(CC) $(MUSASHI_CFLAGS) test/16_test_pmmu.c $(MUSASHI_OBJS) -lm -o $(BUILD)/$(PLATFORM_DIR)/test_pmmu
	$(BUILD)/$(PLATFORM_DIR)/test_pmmu

# Isolated FMOVEM host test of the 68030 FPU (context switch layout, register lists).
test-fpu: $(MUSASHI_OBJS)
	$(CC) $(MUSASHI_CFLAGS) -Wall -Wextra -Werror test/22_test_fpu_fmovem.c $(MUSASHI_OBJS) -lm -o $(BUILD)/$(PLATFORM_DIR)/test_fpu
	$(BUILD)/$(PLATFORM_DIR)/test_fpu

# GDB RSP gegen ein synthetisches 68k-ROM: Registers, Memory, Breakpoints, Continue, Step.
test-gdbstub: $(BUILD)/$(PLATFORM_DIR)/q9.exe
	python3 test/test_gdbstub.py $(BUILD)/$(PLATFORM_DIR)/q9.exe

# H1: Symbolquellen fuer dynamische OS-9-Module (.map bevorzugt, .stb als Fallback).
# Prueft COD-Offsets, STB-Codeeintraege, Case-Folding und sichere Modulnamen.
test-symbols:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/15_test_symbols.c src/kernel/q9symbol.c src/kernel/q9line.c -o $(BUILD)/$(PLATFORM_DIR)/test_symbols
	Q9_SYMBOL_DIR=$(CURDIR)/test/fixtures/symbols Q9_LINE_DIR=$(CURDIR)/test/fixtures/symbols $(BUILD)/$(PLATFORM_DIR)/test_symbols

# 5.19b: dateisystem-unabhaengiger Sektor-Roundtrip-Test der CF-Emulation (2026-08-20: nach
# src/devices/cf/cf.c umgezogen, s. dortige Historie) -- reines ATA-PIO-Protokoll gegen
# q9_cf_attach/q9_devtype_cf, ohne 68k-CPU/OS-9/RBF/PCF-Treiber. q9board.c/07_hal_stub.c bleiben
# im Link (cf.c selbst braucht sie nicht mehr, aber devreg.c's Typ-Registry verweist weiterhin
# unbedingt auf q9_devtype_duart68681 aus q9board.c -- vorbestehende Kopplung, s. devreg.c
# g_device_types[], nicht Teil dieser Migration).
test-cf-sector:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/07_test_cf_sector512.c test/07_hal_stub.c \
	    src/devices/cf/cf.c src/devices/duart68681/duart68681.c src/kernel/devreg.c -o $(BUILD)/$(PLATFORM_DIR)/test_cf_sector512
	$(BUILD)/$(PLATFORM_DIR)/test_cf_sector512

# 6.7-Pilot: Rauchtest fuer die selbstbeschreibenden Geraete-Schemata (devschema.h/.c) -- reine
# Datenstruktur-Pruefung, keine Board-/CPU-Abhaengigkeit.
test-devschema:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/08_test_devschema.c src/kernel/devschema.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_devschema
	$(BUILD)/$(PLATFORM_DIR)/test_devschema

# 2026-09-25: Rauchtest fuer DHF (Direct Host Filesystem, docs/HOSTFS_MANAGER_de.md) -- reines
# MMIO-Registerprotokoll gegen q9_devtype_dhf, ohne 68k-CPU/OS-9-Treiber, analog test-cf-sector.
# Hoertest der Host-Tonausgabe: 2 s Sinus 440 Hz ueber den Lautsprecher. Bewusst NICHT in "test"
# (braucht ein Audiogeraet und macht Laerm).
test-audio-tone:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) $(AUDIO_FLAGS) test/17_test_audio_tone.c $(AUDIO_SRC) \
	    $(AUDIO_LIBS) -lm -o $(BUILD)/$(PLATFORM_DIR)/test_audio_tone
	$(BUILD)/$(PLATFORM_DIR)/test_audio_tone

# Hoerdemo des YM2151-Kerns (Q9-Flux-Devices/ym2151) ueber die Host-Tonausgabe: Musik + Effekte,
# noch ohne Emulator. Ebenfalls nicht in "test".
YM2151_SRC = ../Q9-Flux-Devices/ym2151/src/ym2151.c
YM2151_HDR = ../Q9-Flux-Devices/ym2151/src/ym2151.h
demo-ym2151:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) $(AUDIO_FLAGS) test/18_demo_ym2151.c $(YM2151_SRC) $(AUDIO_SRC) \
	    $(AUDIO_LIBS) -lm -o $(BUILD)/$(PLATFORM_DIR)/demo_ym2151
	$(BUILD)/$(PLATFORM_DIR)/demo_ym2151

# YM2151-Busadapter ohne Tonausgabe (Registerfenster, Timer-IRQ in Wanduhrzeit, Reset).
test-ym2151:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I../Q9-Flux-Devices/ym2151/src ../Q9-Flux-Devices/ym2151/tests/test_ym2151.c $(YM2151_SRC) \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_ym2151
	$(BUILD)/$(PLATFORM_DIR)/test_ym2151
	$(CC) $(CFLAGS) test/19_test_ym2151_dev.c src/devices/ym2151/q9_ym2151.c $(YM2151_SRC) $(AUDIO_SRC) \
	    src/devices/audioout/mixer.c -o $(BUILD)/$(PLATFORM_DIR)/test_ym2151_dev
	$(BUILD)/$(PLATFORM_DIR)/test_ym2151_dev

# VS1053b: Kern-Unit-Tests (mit tests/data/sine440.mp3, daher im Kernverzeichnis ausgefuehrt) und
# Busadapter + Mischer (Registerfenster, DREQ-IRQ, Mischen zweier Quellen).
VS1053_SRC = ../Q9-Flux-Devices/vs1053/src/vs1053.c ../Q9-Flux-Devices/vs1053/src/flacdec.c
test-vs1053: $(MINIMP3_OBJ)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I../Q9-Flux-Devices/vs1053/src ../Q9-Flux-Devices/vs1053/tests/test_vs1053.c $(VS1053_SRC) \
	    $(MINIMP3_OBJ) -o $(BUILD)/$(PLATFORM_DIR)/test_vs1053
	cd ../Q9-Flux-Devices/vs1053 && $(CURDIR)/$(BUILD)/$(PLATFORM_DIR)/test_vs1053
	$(CC) $(CFLAGS) test/20_test_vs1053_dev.c src/devices/vs1053/q9_vs1053.c $(VS1053_SRC) $(MINIMP3_OBJ) \
	    src/devices/ym2151/q9_ym2151.c $(YM2151_SRC) $(AUDIO_SRC) src/devices/audioout/mixer.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_vs1053_dev
	$(BUILD)/$(PLATFORM_DIR)/test_vs1053_dev

# Klangregler (LMC1992-Art): Kern-Unit-Tests (brauchen sin/log10, daher -lm nur hier) und
# Busadapter am Mischer (Register, Quellenwahl, Lautstaerke der Summe).
LMC1992_SRC = ../Q9-Flux-Devices/lmc1992/src/lmc1992.c
test-lmc1992:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I../Q9-Flux-Devices/lmc1992/src ../Q9-Flux-Devices/lmc1992/tests/test_lmc1992.c $(LMC1992_SRC) \
	    -lm -o $(BUILD)/$(PLATFORM_DIR)/test_lmc1992
	$(BUILD)/$(PLATFORM_DIR)/test_lmc1992
	$(CC) $(CFLAGS) test/21_test_lmc1992_dev.c src/devices/lmc1992/q9_lmc1992.c $(LMC1992_SRC) \
	    src/devices/audioout/mixer.c $(AUDIO_SRC) -o $(BUILD)/$(PLATFORM_DIR)/test_lmc1992_dev
	$(BUILD)/$(PLATFORM_DIR)/test_lmc1992_dev

# Gravis UltraSound GF1: Kern-Unit-Tests (Stimmen, DRAM, Lautstaerke, Panorama, Timer, IRQs).
GF1_SRC = ../Q9-Flux-Devices/gf1/src/gf1.c
test-gf1:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I../Q9-Flux-Devices/gf1/src ../Q9-Flux-Devices/gf1/tests/test_gf1.c $(GF1_SRC) \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_gf1
	$(BUILD)/$(PLATFORM_DIR)/test_gf1

test-dhf:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/13_test_dhf.c src/devices/dhf/q9_dhf.c src/devices/dhf/dhf_emu_device.c ../Q9-Flux-Devices/DHF/src/dhf_host_fs.c src/devices/dhf/dhf_socket_client.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_dhf
	$(BUILD)/$(PLATFORM_DIR)/test_dhf

# 2026-09-25: Ende-zu-Ende-Gegenstueck zu test-dhf -- laedt das ECHTE, per psect gebaute 68k-
# Treibermodul (Q9-OS/Q9-DHF-68k/driver/dhfdrv_68k.a, s. $(DHFDRV_MOD) oben) in Gast-RAM und fuehrt
# dessen Init/Read/Write/GetStat/SetStat-Einspruenge ueber die echte Musashi-CPU aus, inklusive
# echter MMIO-Bus-Weiterleitung an q9_devtype_dhf (dasselbe Geraet wie test-io-dispatch). Braucht
# denselben Quelldatei-/Musashi-Objektsatz wie test-io-dispatch, s. dortiger Kommentar.
test-dhf-driver: $(MUSASHI_OBJS) $(DEVDESC_OBJS) $(DHFDRV_MOD)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -DQ9_HAVE_M68K -I$(MUSASHI_DIR) -I$(MUSASHI_GEN) \
	    test/14_test_dhf_driver.c test/07_hal_stub.c \
	    src/kernel/m68krt.c src/kernel/q9board.c src/kernel/boardcfg.c src/kernel/devschema.c src/kernel/devdesc.c src/kernel/devreg.c \
	    src/devices/cf/cf.c \
	    src/devices/duart68681/duart68681.c src/devices/rtc72421/rtc72421.c \
	    src/devices/timer_irq/timer_irq.c src/devices/nettty/nettty.c \
	    src/devices/remap/remap.c \
	    src/devices/mc6845/mc6845.c src/devices/clut/clut.c \
	    src/devices/nic/q9nic.c src/devices/framebuf/framebuf.c \
	    src/devices/dhf/q9_dhf.c src/devices/dhf/dhf_emu_device.c ../Q9-Flux-Devices/DHF/src/dhf_host_fs.c src/devices/dhf/dhf_socket_client.c \
	    src/devices/i82786/q9_i82786.c ../Q9-Flux-Devices/i82786/src/i82786.c ../Q9-Flux-Devices/i82786/src/i82786_dp.c ../Q9-Flux-Devices/i82786/src/i82786_gp.c \
	    src/devices/ym2151/q9_ym2151.c ../Q9-Flux-Devices/ym2151/src/ym2151.c src/devices/audioout/audioout.c \
	    src/devices/vs1053/q9_vs1053.c ../Q9-Flux-Devices/vs1053/src/vs1053.c ../Q9-Flux-Devices/vs1053/src/flacdec.c \
	    src/devices/lmc1992/q9_lmc1992.c ../Q9-Flux-Devices/lmc1992/src/lmc1992.c src/devices/audioout/mixer.c \
	    src/devices/gf1/q9_gf1.c ../Q9-Flux-Devices/gf1/src/gf1.c \
	    $(MUSASHI_OBJS) $(DEVDESC_OBJS) $(HOST_EXTRA_LIBS) -o $(BUILD)/$(PLATFORM_DIR)/test_dhf_driver
	$(BUILD)/$(PLATFORM_DIR)/test_dhf_driver

# Hardware-Vereinheitlichung (2026-08-20), Pilot "cf": Rauchtest fuer devdesc.h/.c -- Registry-
# Lookup + typspezifische Felder (q9_devdesc_cf.extra_fields aus cf.c) + gemeinsame Basisfelder
# (q9_devschema_common_fields). Reine Datenstruktur-Pruefung wie test-devschema, keine Board-/CPU-
# Abhaengigkeit trotz cf.c im Link (dessen ATA-PIO-Funktionen werden hier gar nicht aufgerufen).
test-devdesc: $(DEVDESC_OBJS)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/12_test_devdesc.c test/07_hal_stub.c $(DEVDESC_SRC) $(DEVDESC_OBJS) \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_devdesc
	$(BUILD)/$(PLATFORM_DIR)/test_devdesc

# 5.18-Fortsetzung: useSlot/slot (boardcfg.h/.c) -- Adressberechnung + Parser-Fehlerpfade, reine
# Datenstruktur-/Parser-Pruefung, kein Board/keine CPU. Schreibt eine wegwerfbare Scratch-.q9-Datei
# im PLATFORM_DIR (portabel statt /tmp, von "make clean" erfasst).
test-useslot: $(DEVDESC_OBJS)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/10_test_useslot.c test/07_hal_stub.c src/kernel/boardcfg.c \
	    $(DEVDESC_SRC) $(DEVDESC_OBJS) \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_useslot
	cd $(BUILD)/$(PLATFORM_DIR) && ./test_useslot

# Q9FLUX_EDITOR_de.md 4.7: q9_board_cfg_save() (boardcfg.h/.c) -- Gegenstueck zu q9_board_cfg_load(),
# reine Datenstruktur-/Serialisierungs-Pruefung (Load+Save+Load-Roundtrip inkl. [cfN]-Abschnitte und
# relativer Pfade). Schreibt wegwerfbare Scratch-.q9-Dateien im PLATFORM_DIR (wie test-useslot).
test-boardcfg-save: $(DEVDESC_OBJS)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) test/11_test_boardcfg_save.c test/07_hal_stub.c src/kernel/boardcfg.c \
	    $(DEVDESC_SRC) $(DEVDESC_OBJS) \
	    -o $(BUILD)/$(PLATFORM_DIR)/test_boardcfg_save
	cd $(BUILD)/$(PLATFORM_DIR) && ./test_boardcfg_save

# 5.18 (zweiter Teilschritt): gezielte Absicherung fuer die neue I/O-Dispatch-Tabelle in m68krt.c
# (eindeutiger Slot / kleineres Fenster als der Slot / mehrdeutiger Slot MC6845+CLUT / komplett
# unregistrierter Slot) -- direkt ueber die echten m68k_read/write_memory_*-Funktionen, s.
# test/09_test_io_dispatch.c Kopfkommentar. Braucht dieselben Musashi-Objekte wie "host".
test-io-dispatch: $(MUSASHI_OBJS) $(DEVDESC_OBJS)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -DQ9_HAVE_M68K -I$(MUSASHI_DIR) -I$(MUSASHI_GEN) \
	    test/09_test_io_dispatch.c test/07_hal_stub.c \
	    src/kernel/m68krt.c src/kernel/q9board.c src/kernel/boardcfg.c src/kernel/devschema.c src/kernel/devdesc.c src/kernel/devreg.c \
	    src/devices/cf/cf.c \
	    src/devices/duart68681/duart68681.c src/devices/rtc72421/rtc72421.c \
	    src/devices/timer_irq/timer_irq.c src/devices/nettty/nettty.c \
	    src/devices/remap/remap.c \
	    src/devices/mc6845/mc6845.c src/devices/clut/clut.c \
	    src/devices/nic/q9nic.c src/devices/framebuf/framebuf.c \
	    src/devices/dhf/q9_dhf.c src/devices/dhf/dhf_emu_device.c ../Q9-Flux-Devices/DHF/src/dhf_host_fs.c src/devices/dhf/dhf_socket_client.c \
	    src/devices/i82786/q9_i82786.c ../Q9-Flux-Devices/i82786/src/i82786.c ../Q9-Flux-Devices/i82786/src/i82786_dp.c ../Q9-Flux-Devices/i82786/src/i82786_gp.c \
	    src/devices/ym2151/q9_ym2151.c ../Q9-Flux-Devices/ym2151/src/ym2151.c src/devices/audioout/audioout.c \
	    src/devices/vs1053/q9_vs1053.c ../Q9-Flux-Devices/vs1053/src/vs1053.c ../Q9-Flux-Devices/vs1053/src/flacdec.c \
	    src/devices/lmc1992/q9_lmc1992.c ../Q9-Flux-Devices/lmc1992/src/lmc1992.c src/devices/audioout/mixer.c \
	    src/devices/gf1/q9_gf1.c ../Q9-Flux-Devices/gf1/src/gf1.c \
	    $(MUSASHI_OBJS) $(DEVDESC_OBJS) $(HOST_EXTRA_LIBS) -o $(BUILD)/$(PLATFORM_DIR)/test_io_dispatch
	$(BUILD)/$(PLATFORM_DIR)/test_io_dispatch

# Editor-Grundstein (tools/q9-flux-editor/, docs/Q9FLUX_EDITOR_de.md): Selbsttest fuer die rohen
# ANSI-/VT100-Escape-Primitive (q9_ansi.h/.c) -- Byte-Vergleich + Ruecklese-Parse gegen den
# Standard, kein echtes Terminal noetig. Bewusst OHNE rekursives "$(MAKE) -C" (2026-08-14
# gefunden: bricht mit derselben MAKE=os9make -e-Umgebungsvergiftung wie beim NuttX-Fetch-Skript,
# s. test/riscv/fetch-nuttx.sh-Kommentar) -- direkter Aufruf wie bei den anderen test-*-Zielen.
# "make -C tools/q9-flux-editor demo" fuer die interaktive Sichtpruefung (separat, kein Teil von
# "make test" -- braucht ein echtes Terminal, dort ist rekursives Make als manueller Aufruf ok).
test-ansi:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/ansi_selftest.c tools/q9-flux-editor/src/q9_ansi.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/ansi_selftest
	$(BUILD)/$(PLATFORM_DIR)/ansi_selftest

# Bildschirmpuffer auf q9_ansi.h aufgesetzt (q9_screenbuf.h/.c, 2026-08-16, Q9FLUX_EDITOR_de.md
# Abschnitt 2: modaler Dialog braucht Bildschirmbereich-Sichern/Wiederherstellen). Gleiches Muster
# wie test-ansi: direkter Aufruf, kein rekursives "$(MAKE) -C".
test-screenbuf:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/screenbuf_selftest.c \
	    tools/q9-flux-editor/src/q9_screenbuf.c tools/q9-flux-editor/src/q9_ansi.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/screenbuf_selftest
	$(BUILD)/$(PLATFORM_DIR)/screenbuf_selftest

# UI-Zeichenroutinen auf q9_screenbuf.h aufgesetzt (q9_widgets.h/.c, 2026-08-16, erster Baustein
# draw_frame -- ASCII-Rahmen mit optionalem mittigen Titel). Gleiches Muster wie test-ansi/
# test-screenbuf: direkter Aufruf, kein rekursives "$(MAKE) -C".
test-widgets:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/widgets_selftest.c \
	    tools/q9-flux-editor/src/q9_widgets.c tools/q9-flux-editor/src/q9_screenbuf.c \
	    tools/q9-flux-editor/src/q9_ansi.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/widgets_selftest
	$(BUILD)/$(PLATFORM_DIR)/widgets_selftest

# Prozess-Spawn-Wrapper (q9_procspawn.h/.c, 2026-08-16) -- Grundlage fuer den "Start"-Button:
# Emulator als Kindprozess im selben Terminal starten, blockierend warten, danach zurueck zum
# Editor (Andreas' Entscheidung, s. Q9FLUX_EDITOR_de.md). Gleiches Muster wie die anderen
# test-*-Ziele: direkter Aufruf, kein rekursives "$(MAKE) -C".
test-procspawn:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/procspawn_selftest.c \
	    tools/q9-flux-editor/src/q9_procspawn.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/procspawn_selftest
	$(BUILD)/$(PLATFORM_DIR)/procspawn_selftest

# Tastatur-Rohmodus + Tastenerkennung (q9_input.h/.c, 2026-08-16) -- letzter Grundbaustein aus
# Q9FLUX_EDITOR_de.md (Pfeiltasten/Enter/Escape/Strg-C, eigener Rohmodus unabhaengig von src/hal,
# s. dortiger Kopfkommentar). Testet nur den reinen, plattformunabhaengigen Decode-Kern
# (q9_input_decode) -- die echte Terminal-I/O-Huelle (q9_input_read_key) ist per Definition nicht
# automatisiert testbar, wurde aber manuell per expect/pty end-to-end verifiziert (s. PR). Gleiches
# Muster wie die anderen test-*-Ziele: direkter Aufruf, kein rekursives "$(MAKE) -C".
test-input:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/input_selftest.c \
	    tools/q9-flux-editor/src/q9_input.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/input_selftest
	$(BUILD)/$(PLATFORM_DIR)/input_selftest

# Scrollbare Listenansicht (q9_listview.h/.c, 2026-08-16) -- Andreas' Frage "Koennte man einen
# Bereich Scrollbar machen?" fuer den Config-Startbildschirm (mehr Felder/Hardware-Eintraege als
# sichtbar). Gleiches Muster wie die anderen test-*-Ziele: direkter Aufruf, kein rekursives
# "$(MAKE) -C".
test-listview:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/listview_selftest.c \
	    tools/q9-flux-editor/src/q9_listview.c tools/q9-flux-editor/src/q9_screenbuf.c \
	    tools/q9-flux-editor/src/q9_ansi.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/listview_selftest
	$(BUILD)/$(PLATFORM_DIR)/listview_selftest

# Verzeichnis-Scan mit Name/Datum/Groesse (q9_filelist.h/.c, 2026-08-17) -- Grundlage fuer den
# kommenden Datei-Auswahl-Dialog. Legt/entfernt ein echtes Scratch-Verzeichnis im CWD waehrend des
# Laufs (wie test/10_test_useslot.c's Scratch-Datei) -- kein Sonderfall, gleiches Muster wie die
# anderen test-*-Ziele: direkter Aufruf, kein rekursives "$(MAKE) -C".
test-filelist:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/filelist_selftest.c \
	    tools/q9-flux-editor/src/q9_filelist.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/filelist_selftest
	$(BUILD)/$(PLATFORM_DIR)/filelist_selftest

# Modaler Datei-Auswahl-Dialog (q9_filedialog.h/.c, 2026-08-17) -- task #20, komponiert
# q9_filelist+q9_listview+q9_screenbuf zu einem echten Dialog. Prueft nur die Zustandslogik
# (Fokus-/Filter-Zyklus, Escape/Enter), kein Sichtvergleich (wie widgets/listview).
test-filedialog:
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) tools/q9-flux-editor/test/filedialog_selftest.c \
	    tools/q9-flux-editor/src/q9_filedialog.c tools/q9-flux-editor/src/q9_filelist.c \
	    tools/q9-flux-editor/src/q9_listview.c tools/q9-flux-editor/src/q9_screenbuf.c \
	    tools/q9-flux-editor/src/q9_input.c tools/q9-flux-editor/src/q9_ansi.c \
	    -o $(BUILD)/$(PLATFORM_DIR)/filedialog_selftest
	$(BUILD)/$(PLATFORM_DIR)/filedialog_selftest

#───────────────────────────────────────────────────────────────────────────────────────────────
# test-riscv: ISA-Prueflauf fuer den vendorierten RISC-V-Kern (third_party/tinyemu).
# Bewusst OHNE Board -- nur RAM und das HTIF-Meldewort; damit prueft der Lauf ausschliesslich die
# CPU. Schlaegt hier etwas fehl, kennt man die INSTRUKTION statt nur "bootet nicht".
# Die Testbinaerdateien sind Fremdmaterial und NICHT eingecheckt:
#     test/riscv/fetch-isa-tests.sh 32     (einmalig, holt+baut riscv-tests)
#     make test-riscv
# RVXLEN=64 baut den Kern in 64 Bit (dann auch fetch-isa-tests.sh 64 laufen lassen).
#───────────────────────────────────────────────────────────────────────────────────────────────
RVXLEN      ?= 32
TINYEMU_DIR  = third_party/tinyemu
RVTEST_SRC   = $(TINYEMU_DIR)/riscv_cpu.c $(TINYEMU_DIR)/iomem.c \
               $(TINYEMU_DIR)/cutils.c $(TINYEMU_DIR)/softfp.c
RVTEST_DIR   = $(BUILD)/riscv-tests/rv$(RVXLEN)

test-riscv: $(BUILD)/$(PLATFORM_DIR)/rvtest_runner
	@if [ ! -d "$(RVTEST_DIR)" ]; then \
	    echo "  Testbinaerdateien fehlen -- zuerst: test/riscv/fetch-isa-tests.sh $(RVXLEN)"; \
	    exit 1; \
	fi
	@test/riscv/run-isa-tests.sh $(RVXLEN)

$(BUILD)/$(PLATFORM_DIR)/rvtest_runner: test/rvtest_runner.c $(RVTEST_SRC)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I$(TINYEMU_DIR) -Itest/riscv -DMAX_XLEN=$(RVXLEN) -DCONFIG_RISCV_MAX_XLEN=$(RVXLEN) \
	    test/rvtest_runner.c test/riscv/rvelf.c $(RVTEST_SRC) -o $@

#───────────────────────────────────────────────────────────────────────────────────────────────
# test-rvboard: Lebenszeichen auf einem minimalen RISC-V-Board (RAM + 16550-UART).
# Prueft zwei Wege, die der ISA-Prueflauf NICHT beruehrt: den Geraete-Rueckrufpfad des Kerns
# (cpu_register_device) und dass wir eigene Gastprogramme durchgaengig bauen koennen.
# Speicherkarte nach QEMU "virt" (UART0 0x10000000, RAM 0x80000000) -- damit sind spaeter
# dieselben Abbilder und ein Gegenvergleich mit qemu-system-riscv32 moeglich.
# Braucht die RISC-V-Toolchain; ohne sie wird der Test uebersprungen statt fehlzuschlagen.
#───────────────────────────────────────────────────────────────────────────────────────────────
RVGCC       ?= riscv64-elf-gcc
RVGUEST_DIR  = test/riscv/hello
RVGUEST_ELF  = $(BUILD)/riscv-tests/hello.elf
RVBOARD_SRC  = test/rvboard_hello.c test/riscv/rvelf.c src/devices/uart16550/uart16550.c

test-rvboard:
	@if ! command -v $(RVGCC) >/dev/null 2>&1; then \
	    echo "warn  test-rvboard: $(RVGCC) fehlt -- uebersprungen"; \
	    echo "      macOS: brew install riscv64-elf-gcc riscv64-elf-binutils"; \
	    exit 0; \
	fi; \
	mkdir -p $(BUILD)/riscv-tests $(BUILD)/$(PLATFORM_DIR); \
	$(RVGCC) -march=rv32im -mabi=ilp32 -static -mcmodel=medany -nostdlib -nostartfiles -O2 \
	    -T $(RVGUEST_DIR)/link.ld $(RVGUEST_DIR)/start.S $(RVGUEST_DIR)/hello.c \
	    -o $(RVGUEST_ELF) || exit 1; \
	$(CC) $(CFLAGS) -I$(TINYEMU_DIR) -Itest/riscv -Isrc/devices/uart16550 \
	    -DMAX_XLEN=32 -DCONFIG_RISCV_MAX_XLEN=32 \
	    $(RVBOARD_SRC) $(RVTEST_SRC) -o $(BUILD)/$(PLATFORM_DIR)/rvboard_hello || exit 1; \
	out=$$($(BUILD)/$(PLATFORM_DIR)/rvboard_hello $(RVGUEST_ELF) 2>&1); \
	echo "$$out" | sed 's/^/      /'; \
	if echo "$$out" | grep -q "Summe 1..100 = 5050" && echo "$$out" | grep -q "angehalten (wfi)"; then \
	    echo "ok    test-rvboard: Gastprogramm laeuft, UART-Ausgabe und Rechenergebnis stimmen"; \
	else \
	    echo "FAIL  test-rvboard: erwartete Ausgabe fehlt"; exit 1; \
	fi

#───────────────────────────────────────────────────────────────────────────────────────────────
# test-rvtimer: Stufe 2b des RISC-V-Bring-up -- CLINT-Timer-Interrupt sauber abfangen.
# Bewusst noch KEIN fremdes Betriebssystem: ein eigenes Testprogramm, das einen Trap-Handler
# einrichtet und funfmal per "wfi" auf einen periodischen Timer-Interrupt wartet. Prueft die
# Interrupt-Maschinerie isoliert, bevor xv6/FreeRTOS/... dazukommen (Arbeitsplan Phase 6).
# Braucht die RISC-V-Toolchain; ohne sie wird der Test uebersprungen statt fehlzuschlagen.
#───────────────────────────────────────────────────────────────────────────────────────────────
RVTIMER_DIR  = test/riscv/timer
RVTIMER_ELF  = $(BUILD)/riscv-tests/timer_test.elf
RVTIMER_SRC  = test/rvboard_timer.c test/riscv/rvelf.c src/devices/uart16550/uart16550.c \
               src/devices/clint/clint.c

test-rvtimer:
	@if ! command -v $(RVGCC) >/dev/null 2>&1; then \
	    echo "warn  test-rvtimer: $(RVGCC) fehlt -- uebersprungen"; \
	    exit 0; \
	fi; \
	mkdir -p $(BUILD)/riscv-tests $(BUILD)/$(PLATFORM_DIR); \
	$(RVGCC) -march=rv32im_zicsr -mabi=ilp32 -static -mcmodel=medany -nostdlib -nostartfiles -O2 \
	    -T $(RVTIMER_DIR)/link.ld $(RVTIMER_DIR)/start.S $(RVTIMER_DIR)/trap.S \
	    $(RVTIMER_DIR)/timer_test.c -o $(RVTIMER_ELF) || exit 1; \
	$(CC) $(CFLAGS) -I$(TINYEMU_DIR) -Itest/riscv -Isrc/devices/uart16550 -Isrc/devices/clint \
	    -DMAX_XLEN=32 -DCONFIG_RISCV_MAX_XLEN=32 \
	    $(RVTIMER_SRC) $(RVTEST_SRC) -o $(BUILD)/$(PLATFORM_DIR)/rvboard_timer || exit 1; \
	out=$$($(BUILD)/$(PLATFORM_DIR)/rvboard_timer $(RVTIMER_ELF) 2>&1); \
	echo "$$out" | sed 's/^/      /'; \
	if echo "$$out" | grep -q "Interrupts behandelt: 5" && echo "$$out" | grep -q "Stromsparzustand"; then \
	    echo "ok    test-rvtimer: genau 5 Timer-Interrupts behandelt, sauber angehalten"; \
	else \
	    echo "FAIL  test-rvtimer: erwartete Ausgabe fehlt (Interrupt-Sturm oder Haenger?)"; exit 1; \
	fi

#───────────────────────────────────────────────────────────────────────────────────────────────
# test-rvnuttx: Stufe 3 des RISC-V-Bring-up -- ein echtes, fremdes Betriebssystem (NuttX,
# rv-virt:nsh) interaktiv zum Laufen bringen. Braucht RAM + UART + CLINT + PLIC (test-rvtimer
# beweist nur CLINT, hier kommt PLIC als viertes Geraet dazu, s. docs/RISCV.md).
#
# NuttX selbst wird NICHT automatisch geholt (mehrstufige Toolchain-/Werkzeugkette, s. Kopf von
# test/riscv/fetch-nuttx.sh) -- einmalig von Hand:
#     test/riscv/fetch-nuttx.sh
#     make test-rvnuttx
#───────────────────────────────────────────────────────────────────────────────────────────────
RVNUTTX_ELF  = $(BUILD)/riscv-tests/nuttx_nsh.elf
RVNUTTX_SRC  = test/rvboard_nuttx.c test/riscv/rvelf.c src/devices/uart16550/uart16550.c \
               src/devices/clint/clint.c src/devices/plic/plic.c

test-rvnuttx: $(BUILD)/$(PLATFORM_DIR)/rvboard_nuttx
	@if [ ! -f "$(RVNUTTX_ELF)" ]; then \
	    echo "  $(RVNUTTX_ELF) fehlt -- zuerst: test/riscv/fetch-nuttx.sh"; \
	    exit 1; \
	fi
	@out=$$(printf 'uname -a\nhello\nexit\n' | $(BUILD)/$(PLATFORM_DIR)/rvboard_nuttx $(RVNUTTX_ELF) 2>&1); \
	echo "$$out" | sed 's/^/      /'; \
	if echo "$$out" | grep -q "NuttShell (NSH)" && echo "$$out" | grep -q "risc-v rv-virt" \
	   && echo "$$out" | grep -q "Hello, World"; then \
	    echo "ok    test-rvnuttx: NuttX bootet, Shell antwortet, ein echtes Programm laeuft"; \
	else \
	    echo "FAIL  test-rvnuttx: erwartete Ausgabe fehlt"; exit 1; \
	fi

$(BUILD)/$(PLATFORM_DIR)/rvboard_nuttx: test/rvboard_nuttx.c $(RVNUTTX_SRC) $(RVTEST_SRC)
	@mkdir -p $(BUILD)/$(PLATFORM_DIR)
	$(CC) $(CFLAGS) -I$(TINYEMU_DIR) -Itest/riscv -Isrc/devices/uart16550 -Isrc/devices/clint \
	    -Isrc/devices/plic -DMAX_XLEN=32 -DCONFIG_RISCV_MAX_XLEN=32 \
	    $(RVNUTTX_SRC) $(RVTEST_SRC) -o $@

#───────────────────────────────────────────────────────────────────────────────────────────────
# test-rvextirq: eigenstaendige Regressionsabsicherung fuer den in Stufe 3 gefundenen Kernfehler
# (mie-Schreibmaske ohne MIP_MEIP, s. docs/RISCV.md und test/riscv/extirq/extirq_test.c). BEWUSST
# OHNE NuttX -- braucht nur die normale riscv64-elf-gcc-Toolchain, laeuft in Millisekunden. Die
# einzige Absicherung dieses Fehlers, die nicht an der schweren NuttX-Werkzeugkette haengt.
#───────────────────────────────────────────────────────────────────────────────────────────────
RVEXTIRQ_DIR  = test/riscv/extirq
RVEXTIRQ_ELF  = $(BUILD)/riscv-tests/extirq_test.elf
RVEXTIRQ_SRC  = test/rvboard_extirq.c test/riscv/rvelf.c src/devices/uart16550/uart16550.c \
                src/devices/plic/plic.c

test-rvextirq:
	@if ! command -v $(RVGCC) >/dev/null 2>&1; then \
	    echo "warn  test-rvextirq: $(RVGCC) fehlt -- uebersprungen"; \
	    exit 0; \
	fi; \
	mkdir -p $(BUILD)/riscv-tests $(BUILD)/$(PLATFORM_DIR); \
	$(RVGCC) -march=rv32im_zicsr -mabi=ilp32 -static -mcmodel=medany -nostdlib -nostartfiles -O2 \
	    -T $(RVEXTIRQ_DIR)/link.ld $(RVEXTIRQ_DIR)/start.S $(RVEXTIRQ_DIR)/trap.S \
	    $(RVEXTIRQ_DIR)/extirq_test.c -o $(RVEXTIRQ_ELF) || exit 1; \
	$(CC) $(CFLAGS) -I$(TINYEMU_DIR) -Itest/riscv -Isrc/devices/uart16550 -Isrc/devices/plic \
	    -DMAX_XLEN=32 -DCONFIG_RISCV_MAX_XLEN=32 \
	    $(RVEXTIRQ_SRC) $(RVTEST_SRC) -o $(BUILD)/$(PLATFORM_DIR)/rvboard_extirq || exit 1; \
	out=$$(printf 'abcde' | $(BUILD)/$(PLATFORM_DIR)/rvboard_extirq $(RVEXTIRQ_ELF) 2>&1); \
	echo "$$out" | sed 's/^/      /'; \
	if echo "$$out" | grep -q "Interrupts behandelt: 5"; then \
	    echo "ok    test-rvextirq: externer PLIC-Interrupt (mie.MEIE) funktioniert"; \
	else \
	    echo "FAIL  test-rvextirq: mie.MEIE-Regression -- externe Interrupts kommen nicht an"; exit 1; \
	fi

#───────────────────────────────────────────────────────────────────────────────────────────────
# 6.8: TARGET waehlt die GAST-Zielarchitektur (nicht zu verwechseln mit PLATFORM, der
# Wirtsmaschine, s.o.) -- Default m68k = heutiges "make host"-Verhalten voellig unveraendert.
# Bewusst KEIN Umbau von src/kernel/ in common/+<arch>/-Unterordner und KEINE
# build/<platform>/<target>/-Verschachtelung: zwischen dem 68k-Board und den RISC-V-Bring-up-
# Stufen gibt es noch keine echte gemeinsame Basis (s. docs/RISCV.md) und die bestehenden
# Artefaktnamen (q9.exe, rvboard_*) kollidieren nicht -- weitere Aufspaltung waere reine
# Vorratshaltung ohne heutigen Nutzen. "build" ist deshalb ein duenner Dispatch auf die
# bestehenden, unveraenderten Targets, kein struktureller Umbau (6.2-Klaerung 2026-08-13: ob
# TARGET je Ziel spaeter eigene Binaries/Pfade braucht, ist bewusst offen -- Andreas selbst noch
# unsicher).
#
# TARGET=riscv32 baut bewusst NUR die drei Bring-up-Stufen, die ohne vorheriges manuelles Holen
# von Fremdmaterial auskommen (test-rvboard/test-rvtimer/test-rvextirq -- brauchen nur die
# riscv64-elf-gcc-Toolchain, sonst warn+uebersprungen statt Fehler, genau wie bei fehlendem
# gcc/w64devkit fuer TARGET=m68k). test-riscv (ISA-Suite) und test-rvnuttx (NuttX-Boot) brauchen
# vorher je ein einmaliges Fetch-Skript (test/riscv/fetch-isa-tests.sh bzw. fetch-nuttx.sh) und
# blieben deshalb bewusst ausserhalb des Default-Dispatches -- separat aufrufbar wie bisher.
#───────────────────────────────────────────────────────────────────────────────────────────────
TARGET ?= m68k

.PHONY: build
build:
ifeq ($(TARGET),m68k)
	@$(MAKE) host
else ifeq ($(TARGET),riscv32)
	@$(MAKE) test-rvboard test-rvtimer test-rvextirq
	@echo "-> TARGET=riscv32: Bring-up-Rauchtest gebaut/gelaufen (RAM+UART, CLINT-Timer, PLIC-Interrupt)."
	@echo "   Weitere Stufen von Hand: test/riscv/fetch-isa-tests.sh 32 && make test-riscv (ISA-Suite),"
	@echo "   test/riscv/fetch-nuttx.sh && make test-rvnuttx (echtes Betriebssystem)."
else ifeq ($(TARGET),x86_32)
	@echo "TARGET=x86_32: noch nicht implementiert (ARBEITSPLAN 6.4/6.8)"; exit 1
else
	@echo "Unbekanntes TARGET='$(TARGET)' -- erwartet: m68k (Default) | riscv32 | x86_32"; exit 1
endif

clean:
	@# build/riscv-tests/ bleibt bewusst stehen: das ist GEHOLTES Fremdmaterial, dessen
	@# Neubeschaffung eine Netzverbindung braucht. Ein Aufraeumlauf darf einen spaeteren
	@# "make test-riscv" nicht offline unmoeglich machen. "make distclean" raeumt auch das weg.
	@if [ -d $(BUILD) ]; then \
	    find $(BUILD) -mindepth 1 -maxdepth 1 ! -name riscv-tests -exec rm -rf {} + ; \
	fi

distclean: clean
	rm -rf $(BUILD)

.PHONY: test-pmmu test-fpu build host native q9fat test test-cf-sector test-devschema test-devdesc test-io-dispatch test-ansi test-screenbuf test-widgets test-procspawn test-input test-listview test-filelist test-filedialog test-useslot test-dhf test-dhf-driver test-audio-tone demo-ym2151 test-ym2151 test-vs1053 test-lmc1992 test-gf1 test-riscv test-rvboard test-rvtimer test-rvextirq test-rvnuttx test-gdbstub clean distclean

#─────────────────────────────────────────────────────────────────────────────────────────────────
# EOF Makefile                                                                            Ver. 4.50
#─────────────────────────────────────────────────────────────────────────────────────────────────
