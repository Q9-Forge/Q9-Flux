#!/usr/bin/env python3
"""Test flux-pi400 --q9 (Q9 on the Raspberry Pi 400 model).

Without arguments, checks option parsing against a stand-in QEMU that prints
its arguments. With --sd (and optionally --kernel and --qemu), also boots Q9
headless and checks the HDMI screen through the QEMU monitor: the shell
prompt appears, and "dir" typed on the built-in keyboard prints a listing.
The screen is checked by its text lines (bands of lit pixel rows), so no
OCR is needed.

  python3 Q9-Flux-PI400/tests/flux_q9_pi400_test.py \\
      --sd sd.img --kernel q9pi400.img --qemu Q9-Flux-PI400/build/qemu-system-aarch64
"""
import argparse
import os
import socket
import subprocess
import tempfile
import time
from pathlib import Path

component = Path(__file__).resolve().parents[1]
launcher = component / 'bin/flux-pi400'
GiB = 1 << 30


def options_test():
    with tempfile.TemporaryDirectory(prefix='flux-q9-pi400-') as temporary:
        temp = Path(temporary)
        kernel = temp / 'q9pi400.img'
        kernel.write_bytes(b'')
        fake = temp / 'qemu'
        fake.write_text('#!/bin/sh\ncase "$*" in *raspi4b,help*) echo "  pi400=<bool>"; exit 0;; esac\n'
                        'printf "%s\\n" "$@"\n')
        fake.chmod(0o755)

        def card(name, size):
            path = temp / name
            with open(path, 'wb') as f:
                f.truncate(size)
            return path

        def run(*arguments):
            return subprocess.run(['sh', str(launcher), '--qemu', str(fake), *arguments],
                                  capture_output=True, text=True)

        good = run('--q9', str(card('sd.img', 4 * GiB)))
        assert good.returncode == 0, good.stderr
        lines = good.stdout.split('\n')
        assert 'raspi4b,pi400=on' in lines, lines
        assert any(line.startswith('if=sd,index=1,') and line.endswith(',snapshot=on')
                   for line in lines), lines
        assert str(kernel) in lines, lines                      # q9pi400.img beside the card
        assert 'mon:stdio' in lines and '-display' not in lines, lines

        headless = run('--q9', str(temp / 'sd.img'), '--display', 'none',
                       '--monitor-socket', str(temp / 'mon'))
        assert headless.returncode == 0, headless.stderr
        lines = headless.stdout.split('\n')
        assert 'none' in lines and f'unix:{temp / "mon"},server,nowait' in lines, lines

        small = run('--q9', str(card('small.img', 2 * GiB)))
        assert small.returncode == 2 and 'SDHC' in small.stderr, small
        odd = run('--q9', str(card('odd.img', 3 * GiB)))
        assert odd.returncode == 2 and 'power of two' in odd.stderr, odd
        mixed = run('--q9', str(temp / 'sd.img'), '--dtb', str(kernel))
        assert mixed.returncode == 2, mixed
        missing = run('--q9', str(temp / 'sd.img'), '--kernel', str(temp / 'none.img'))
        assert missing.returncode == 2 and 'loader' in missing.stderr, missing

        plain = subprocess.run(['sh', str(launcher), '--qemu', str(temp / 'no-pi400')],
                               capture_output=True, text=True)
        assert plain.returncode == 2, plain
    print('ok    flux-pi400 --q9 options')


class Monitor:
    """QEMU human monitor on a Unix socket."""

    def __init__(self, path, timeout=20):
        end = time.time() + timeout
        while True:
            try:
                self.sock = socket.socket(socket.AF_UNIX)
                self.sock.connect(str(path))
                break
            except OSError:
                self.sock.close()
                if time.time() > end:
                    raise
                time.sleep(0.2)
        self.sock.settimeout(0.5)
        self.drain()

    def drain(self):
        data = b''
        try:
            while True:
                chunk = self.sock.recv(65536)
                if not chunk:
                    break
                data += chunk
        except socket.timeout:
            pass
        return data

    def command(self, line):
        self.sock.sendall(line.encode() + b'\n')
        time.sleep(0.3)
        return self.drain()


def text_lines(ppm):
    """Number of text lines on the screen: bands of rows that hold lit pixels."""
    data = ppm.read_bytes()
    fields = data.split(maxsplit=4)
    if fields[0] != b'P6':
        raise ValueError('not a P6 screendump')
    width, height = int(fields[1]), int(fields[2])
    pixels = fields[4]
    lines, inside = 0, False
    for y in range(height):
        row = pixels[y * width * 3:(y + 1) * width * 3]
        lit = max(row) > 128
        if lit and not inside:
            lines += 1
        inside = lit
    return lines


def boot_test(qemu, sd, kernel, timeout):
    with tempfile.TemporaryDirectory(prefix='flux-q9-pi400-boot-') as temporary:
        temp = Path(temporary)
        monitor_path = temp / 'mon'
        command = ['sh', str(launcher), '--q9', str(sd), '--display', 'none',
                   '--monitor-socket', str(monitor_path)]
        if kernel:
            command += ['--kernel', str(kernel)]
        if qemu:
            command += ['--qemu', str(qemu)]
        serial = open(temp / 'serial.txt', 'wb')
        process = subprocess.Popen(command, stdout=serial, stderr=subprocess.STDOUT)
        failures = 0
        try:
            monitor = Monitor(monitor_path)
            screen = temp / 'screen.ppm'

            def lines_now():
                monitor.command(f'screendump {screen}')
                return text_lines(screen) if screen.exists() else 0

            # The start screen ends with the q9sh prompt. Its length depends on
            # the Q9-OS version (banner and startup), so wait until at least a
            # banner line and the prompt are there and the screen stays still.
            end, before, last = time.time() + timeout, 0, -1
            while time.time() < end and not (before >= 2 and before == last):
                time.sleep(2)
                last, before = before, lines_now()
            good = before >= 2 and before == last
            print(('ok    ' if good else 'FAIL  ') + f'boot to the q9sh prompt ({before} lines)')
            failures += not good
            if good:
                for key in ('d', 'i', 'r', 'ret'):
                    monitor.command(f'sendkey {key}')
                end, after = time.time() + 30, before
                while time.time() < end and after < before + 3:
                    time.sleep(1)
                    after = lines_now()
                good = after >= before + 3
                print(('ok    ' if good else 'FAIL  ') +
                      f'keyboard: dir lists the SD card ({before} -> {after} lines)')
                failures += not good
            monitor.command('quit')
        finally:
            try:
                process.wait(10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            serial.close()
        errors = [line for line in (temp / 'serial.txt').read_text(errors='replace').splitlines()
                  if line.startswith('Q9 boot:')]
        good = not errors
        print(('ok    ' if good else 'FAIL  ') + 'loader messages ' + (' / '.join(errors) or 'none'))
        failures += not good
        return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--sd', type=Path, help='SD image (SDHC, FAT32 partition 1 with q9boot)')
    parser.add_argument('--kernel', type=Path, help='q9pi400.img (default: beside the SD image)')
    parser.add_argument('--qemu', type=Path, help='QEMU with the Q9 Pi 400 model')
    parser.add_argument('--timeout', type=float, default=120, help='seconds to the prompt')
    args = parser.parse_args()
    options_test()
    if args.sd:
        return 1 if boot_test(args.qemu, args.sd, args.kernel, args.timeout) else 0
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
