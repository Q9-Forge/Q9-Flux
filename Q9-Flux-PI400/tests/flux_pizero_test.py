#!/usr/bin/env python3
"""Test flux-pizero (Q9 on the Raspberry Pi Zero model, QEMU raspi0).

Without arguments, checks option parsing against a stand-in QEMU that prints
its arguments. With --sd (and optionally --kernel and --qemu), also boots Q9
headless and runs commands on the serial console: the shell prompt appears,
mdir lists the kernel, dir lists the SD card and devs lists /dd.

  python3 Q9-Flux-PI400/tests/flux_pizero_test.py \\
      --sd sd.img --kernel q9zero.img --qemu qemu-system-arm
"""
import argparse
import os
import selectors
import subprocess
import tempfile
import time
from pathlib import Path

component = Path(__file__).resolve().parents[1]
launcher = component / 'bin/flux-pizero'
GiB = 1 << 30
PROMPT = b'q9$ '


def options_test():
    with tempfile.TemporaryDirectory(prefix='flux-pizero-') as temporary:
        temp = Path(temporary)
        kernel = temp / 'q9zero.img'
        kernel.write_bytes(b'')
        fake = temp / 'qemu'
        fake.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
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
        assert 'raspi0' in lines, lines
        assert f'loader,file={kernel},addr=0x8000,cpu-num=0,force-raw=on' in lines, lines
        assert any(line.startswith('if=sd,format=raw,') and line.endswith(',snapshot=on')
                   for line in lines), lines
        assert 'usb-kbd,port=1.1' in lines and 'usb-mouse,port=1.2' in lines, lines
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
        missing = run('--q9', str(temp / 'sd.img'), '--kernel', str(temp / 'none.img'))
        assert missing.returncode == 2 and 'loader' in missing.stderr, missing
        assert run().returncode == 2
        info = subprocess.run(['sh', str(launcher), '--q9-info'], capture_output=True, text=True)
        assert 'config ARM32/PIZERO' in info.stdout, info
    print('ok    flux-pizero options')


def expect(process, marker, timeout):
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    data = bytearray()
    deadline = time.monotonic() + timeout
    while marker not in data:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not selector.select(remaining):
            return False, bytes(data)
        part = os.read(process.stdout.fileno(), 65536)
        if not part:
            return False, bytes(data)
        data.extend(part)
    selector.close()
    return True, bytes(data)


def boot_test(qemu, sd, kernel, timeout):
    command = ['sh', str(launcher), '--q9', str(sd), '--display', 'none',
               '--monitor-socket', os.path.join(tempfile.gettempdir(), f'flux-pizero-{os.getpid()}')]
    if kernel:
        command += ['--kernel', str(kernel)]
    if qemu:
        command += ['--qemu', str(qemu)]
    process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
    failures = 0
    try:
        good, data = expect(process, PROMPT, timeout)
        print(('ok    ' if good else 'FAIL  ') + 'boot to the q9sh prompt' +
              ('' if good else '  [' + data[-300:].decode(errors='replace') + ']'))
        failures += not good
        if good:
            for line, text in (('mdir', b'kernel'), ('dir /dd', b'CMDS'), ('devs', b'/dd')):
                process.stdin.write(line.encode() + b'\r')
                process.stdin.flush()
                good, data = expect(process, PROMPT, 30)
                good = good and text in data
                print(('ok    ' if good else 'FAIL  ') + line +
                      ('' if good else '  [' + data[-300:].decode(errors='replace') + ']'))
                failures += not good
    finally:
        process.kill()
        process.wait()
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--sd', type=Path, help='SD image (SDHC, FAT32 partition 1 with q9boot)')
    parser.add_argument('--kernel', type=Path, help='q9zero.img (default: beside the SD image)')
    parser.add_argument('--qemu', type=Path, help='qemu-system-arm')
    parser.add_argument('--timeout', type=float, default=120, help='seconds to the prompt')
    args = parser.parse_args()
    options_test()
    if args.sd:
        return 1 if boot_test(args.qemu, args.sd, args.kernel, args.timeout) else 0
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
