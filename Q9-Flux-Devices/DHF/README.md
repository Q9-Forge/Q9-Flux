# Direct Host Filesystem

The common host filesystem implementation and protocol definitions live here.
The 68k emulator uses this backend through its existing adapter. The QEMU
system-bus device is in `qemu/`. Q9 ARM64's manager and driver are in the
sibling `Q9-OS/fileman/dhf` and `Q9-OS/driver/remote/dhf` directories.

Version 1 uses a 32-byte big-endian register block with 32-bit guest addresses.
The QEMU device implements version 2, retaining the first 32 bytes and adding
big-endian high address words at offsets 32 and 36. It also implements commands
30 and 31 for Q9 native owner/group/other permissions and command 32 for
executable access checks. The legacy 68k protocol
and command numbers remain usable. Register I/O is byte-wide; writing the
command byte starts a synchronous request.

The current QEMU `virt` attachment uses its dynamic platform bus at
`0x0c000000` for a single DHF device. Other QEMU machines need their own bus
attachment and device discovery. The host backend is shared; guest managers
and drivers need to be built for each guest architecture. The QEMU frontend and backend are built into the GPL-2.0-or-later QEMU
binary. QEMU DHF requests run
synchronously on the emulator thread. Path confinement uses pathname
resolution and is not an isolation boundary against concurrent host-side
filesystem changes.

See [Q9-Flux-PI400](../../Q9-Flux-PI400/README.md) for build and boot commands.
