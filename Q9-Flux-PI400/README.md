# Q9-Flux-PI400

QEMU reference environment for Raspberry Pi 400 development. The upstream
`raspi4b` machine models the Raspberry Pi 4B with four Cortex-A72 cores and
2 GiB of RAM. Use the Pi 4B device tree for the emulated board. For device
coverage, see the [QEMU Raspberry Pi documentation](https://www.qemu.org/docs/master/system/arm/raspi.html).

## Start the emulator

Install an AArch64 system emulator with `raspi4b` support (QEMU 9.0 or later).
On macOS, Homebrew provides it with `brew install qemu`. From this directory:

```sh
bin/flux-pi400
```

This starts a paused board in the QEMU monitor. Enter `info cpus` to inspect
the four cores and `quit` to exit.

## Boot a Linux guest

Provide a 64-bit Pi kernel, the matching Pi 4B device tree and a raw SD
image. Guest files can be stored in the ignored `local_images/` directory.
QEMU's SD controller expects a power-of-two image size.

```sh
bin/flux-pi400 \
    --kernel local_images/kernel8.img \
    --dtb local_images/bcm2711-rpi-4-b.dtb \
    --image local_images/raspios.img
```

The launcher boots with the PL011 serial console and uses `/dev/mmcblk1p2` as
the root filesystem. Use `--append` if your image needs a different kernel
command line. SD writes go to a temporary snapshot. Press Ctrl+A then X to
exit QEMU or Ctrl+A then C to switch to its monitor.

## Build the pinned QEMU source

As in the x86 component, QEMU runs as an external emulator and its upstream
source is pinned to v11.1.1 in `third_party/qemu` (GPL-2.0-or-later). From the repository
root, initialise it with:

```sh
git submodule update --init Q9-Flux-PI400/third_party/qemu
```

With the [QEMU build dependencies](https://www.qemu.org/docs/master/devel/build-environment.html)
installed, build from this component directory:

```sh
mkdir -p build
cd build
../third_party/qemu/configure --target-list=aarch64-softmmu,arm-softmmu --disable-pvg
make -j4
```

`--disable-pvg` leaves out QEMU's paravirtualized graphics for macOS guests
(`apple-gfx`): Q9 does not use it, and QEMU 11.1.1 does not build it with the
macOS 27 SDK (`PGTask_t` is unavailable there).

The launchers look for `qemu-system-aarch64` beside themselves (packaged copies,
such as the SDK add-on `flux`), then in `build/`, before searching PATH.
Use `--qemu PATH` or `Q9FLUX_PI400_QEMU` to select another executable.

## Q9 ARM64 with direct host filesystem

The shared [DHF device](../Q9-Flux-Devices/DHF/) provides `/dd` directly
from a host directory. The Q9 ARM64 setup uses QEMU's `virt` machine.
The DHF manager and driver are ports of the existing 68k modules.

From the Q9-Flux repository root, install the overlay into the pinned QEMU
checkout and build the emulator:

```sh
git submodule update --init Q9-Flux-PI400/third_party/qemu
python3 Q9-Flux-Devices/DHF/qemu/setup.py
mkdir -p Q9-Flux-PI400/build
cd Q9-Flux-PI400/build
../third_party/qemu/configure --target-list=aarch64-softmmu,arm-softmmu --disable-docs --disable-pvg
ninja qemu-system-aarch64
```

With sibling `Q9-OS` and `Q9-Tools` checkouts, build the Q9 image and create a
local `/dd` from the generated system files:

```sh
cd ../../../Q9-OS
PATH="/opt/homebrew/opt/llvm/bin:$PATH" \
Q9A_MMU=identity Q9A_DHF=1 \
Q9A_DD_CONFIG=driver/remote/dhf/desc/dd.json \
Q9A_EXTRA_DEVICES=driver/remote/dhf/desc/h1.json:driver/remote/dwio/desc/h0.json \
sh kernel/kernel_arm64/build.sh kernel/kernel_arm64/build/dhf
mkdir -p ../Q9SDK/DIST/ARM64/Pi400
cp kernel/kernel_arm64/build/dhf/q9boot.elf ../Q9SDK/DIST/ARM64/Pi400/
cp -R kernel/kernel_arm64/build/dhf/rootfs/DD ../Q9SDK/DIST/ARM64/Pi400/
```

The `cp` command is for creating a new local directory. From Q9-Flux, start
Q9 with:

```sh
Q9-Flux-PI400/bin/flux-q9-arm64 \
  --root ../Q9SDK/DIST/ARM64/Pi400/DD
```

Use `--readonly` to prevent writes. Exit with `halt` or Ctrl+A followed by X.
The launcher accepts `--image` and `--qemu` for different builds. The host
root is exposed directly, so guest writes change its files.

`--memory SIZE` sets the guest RAM, for example `256M` or `1G`. The default is
`128M` (or `Q9FLUX_Q9_MEMORY`); sizes from `32M` to `3G` are accepted. The Q9
loader reads the RAM size from QEMU's device tree and keeps the first 16 MiB
for itself and the kernel, so `mfree` shows about 16 MiB less than SIZE:

```sh
Q9-Flux-PI400/bin/flux-q9-arm64 --root ../Q9SDK/DIST/ARM64/Pi400/DD --memory 256M
```

Q9 uses no RAM above the 4-GiB address, which is why the limit is 3 GiB above
virt's RAM base. With `Q9A_MMU=identity`, the usable RAM ends on a 2-MiB
boundary. Images built before Q9-OS read the device tree always use 128 MiB.

With `Q9A_EXTRA_DEVICES` as above, `/h1` is a second name for `/dd`. `/h0` is an
RFM drive over DriveWire. It needs a running DriveWire server and the
`--drivewire` option with the server's TCP port:

```sh
../DriveWire/swift/.build/release/drivewire-server --tcp-port 65504 \
  --rfm-root ../Q9SDK/DIST/ARM64/DriveWire/rfm-share &
Q9-Flux-PI400/bin/flux-q9-arm64 --root ../Q9SDK/DIST/ARM64/Pi400/DD --drivewire 65504
```

`/h0` then shows the server's `rfm-share/DD`. Without the option, an access to
`/h0` fails and `/dd` and `/h1` work as before.

Run the QEMU register tests, including 64-bit guest addresses, with:

```sh
python3 Q9-Flux-Devices/DHF/qemu/tests/qtest.py Q9-Flux-PI400/build/qemu-system-aarch64
python3 Q9-Flux-Devices/DHF/qemu/tests/qtest.py Q9-Flux-PI400/build/qemu-system-aarch64 --high
python3 ../Q9-OS/kernel/kernel_arm64/tests/dhf_test.py
```

Test `--memory` option parsing, and with a built image also `mfree` for several
RAM sizes, with:

```sh
python3 Q9-Flux-PI400/tests/flux_q9_arm64_test.py
python3 Q9-Flux-PI400/tests/flux_q9_arm64_test.py \
  --image ../Q9SDK/DIST/ARM64/Pi400/q9boot.elf --root ../Q9SDK/DIST/ARM64/Pi400/DD
```

## Q9 on the Raspberry Pi 400

The overlay in [`qemu/`](qemu/) extends the `raspi4b` machine so that the Q9 Pi 400
loader `q9pi400.img` runs unchanged:

- `-drive if=sd,index=1` is the card in the EMMC2 slot, where the Pi 4/400 has its
  SD socket (index 0 stays on the EMMC bus behind the GPIO routing, as before);
- the firmware properties for the GPIO expander (SD I/O voltage, GPIO 132) and
  `NOTIFY_XHCI_RESET` succeed, and EMMC2 runs at 100 MHz;
- `-machine raspi4b,pi400=on` adds the BCM2711 PCIe root complex at `0xfd500000`
  with the VL805 xHCI (1106:3483) on bus 1 and the built-in USB keyboard, and,
  without `-dtb`, a minimal device tree (the Pi firmware passes its own; Q9 only
  reads the memory nodes, which QEMU adds).

The PCIe model covers what the polled Q9 boot driver uses (link status, the
configuration window `0x8000`/`0x9000` and the outbound window CPU `0x6_0000_0000`
to PCI `0xf800_0000`); interrupts are not delivered.

Install the overlay (after the DHF overlay, if used) and build as above:

```sh
python3 Q9-Flux-PI400/qemu/setup.py
cd Q9-Flux-PI400/build && ninja qemu-system-aarch64
```

The SD image must be SDHC like every card Q9 accepts: larger than 2 GiB and, for
QEMU, a power of two. Partition 1 is FAT32 with `q9boot` and the files of the
distribution. Start Q9 with the screen in a window and the keyboard on it:

```sh
Q9-Flux-PI400/bin/flux-pi400 --q9 sd.img --kernel q9pi400.img
```

The kernel defaults to `q9pi400.img` beside the SD image. SD writes go to a
temporary snapshot. Loader errors appear on the serial console (the terminal).
`--display none --monitor-socket PATH` runs headless with the QEMU monitor on a
Unix socket (`sendkey`, `screendump`).

Test the option parsing, and with an SD image also boot, screen and keyboard:

```sh
python3 Q9-Flux-PI400/tests/flux_q9_pi400_test.py
python3 Q9-Flux-PI400/tests/flux_q9_pi400_test.py --sd sd.img --kernel q9pi400.img \
  --qemu Q9-Flux-PI400/build/qemu-system-aarch64
```

The boot test checks the screen by its text lines: the prompt after boot, and
more lines after `dir` typed on the keyboard.

## Q9 on the Raspberry Pi Zero

QEMU's `raspi0` machine (ARM1176, built with the target `arm-softmmu`, upstream as
it is) runs the Q9 ARM32 port of `Q9-OS/kernel/ports/arm32` unchanged. The Q9 shell
is on the serial console, WinMan on the HDMI output:

```sh
Q9-Flux-PI400/bin/flux-pizero --q9 sd.img --kernel q9zero.img
```

The loader `q9zero.img` is loaded raw at `0x8000`, as the Pi firmware does; it
defaults to `q9zero.img` beside the SD image. The SD image is a 4 GiB (SDHC) card
with FAT32 partition 1 holding the `rootfs/DD` files of the ARM32 build (for
example `fat create sd.img --size 4G --tree rootfs/DD`, Q9-Tools). A USB hub with
keyboard and mouse is attached; SD writes go to a temporary snapshot.
`--display none --monitor-socket PATH` runs headless. The launcher looks for
`qemu-system-arm` beside itself, then in `build/`, then in PATH.

Test the option parsing, and with an SD image also the shell on the serial
console (`mdir`, `dir /dd`, `devs`):

```sh
python3 Q9-Flux-PI400/tests/flux_pizero_test.py
python3 Q9-Flux-PI400/tests/flux_pizero_test.py --sd sd.img --kernel q9zero.img \
  --qemu Q9-Flux-PI400/build/qemu-system-arm
```

The full port suite is `python3 kernel/ports/arm32/test.py` in Q9-OS (Arm GNU
Toolchain, `qemu-system-arm` in PATH, mtools).
