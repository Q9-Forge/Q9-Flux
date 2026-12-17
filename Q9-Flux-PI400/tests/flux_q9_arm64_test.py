#!/usr/bin/env python3
"""Test flux-q9-arm64 --memory.

Without arguments, checks option parsing against a stand-in QEMU that prints
its arguments. With --image and --root (and optionally --qemu), also boots
that Q9 image for several RAM sizes and compares mfree in the guest.

  python3 Q9-Flux-PI400/tests/flux_q9_arm64_test.py \\
      --image ../Q9-OS/kernel/kernel_arm64/build/dhf/q9boot.elf \\
      --root ../Q9-OS/kernel/kernel_arm64/build/dhf/rootfs/DD
"""
import argparse
import os
import re
import selectors
import subprocess
import tempfile
import time
from pathlib import Path

component = Path(__file__).resolve().parents[1]
launcher = component / 'bin/flux-q9-arm64'
MiB = 1 << 20
PROMPTS = (b'q9$ ', b'q9> ')            # q9sh; older images


def options_test():
    with tempfile.TemporaryDirectory(prefix='flux-q9-memory-') as temporary:
        temp = Path(temporary)
        root = temp / 'root'
        root.mkdir()
        image = temp / 'q9boot.elf'
        image.write_bytes(b'')
        fake = temp / 'qemu'
        fake.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
        fake.chmod(0o755)

        def run(*arguments, env=None):
            return subprocess.run(['sh', str(launcher), '--root', str(root), '--image', str(image),
                                   '--qemu', str(fake), *arguments], capture_output=True, text=True,
                                  env={**os.environ, **(env or {})})

        def ram(result):
            assert result.returncode == 0, result.stderr
            lines = result.stdout.split('\n')
            return lines[lines.index('-m') + 1]

        assert ram(run()) == '128M'
        for value, expected in (('32M', '32M'), ('256M', '256M'), ('512m', '512M'), ('1G', '1024M'),
                                ('3g', '3072M'), ('3072M', '3072M')):
            assert ram(run('--memory', value)) == expected, value
        assert ram(run(env={'Q9FLUX_Q9_MEMORY': '64M'})) == '64M'
        assert ram(run('--memory', '256M', env={'Q9FLUX_Q9_MEMORY': '64M'})) == '256M'
        for value in ('', '0M', '16M', '31M', '4G', '3073M', '128', '128K', 'M', '0128M', '-1M',
                      '1.5G', '99999M', 'abc'):
            result = run('--memory', value)
            assert result.returncode == 2 and '--memory needs a size' in result.stderr, (value, result)
        result = run('--memory')
        assert result.returncode == 2 and 'Missing argument for --memory' in result.stderr
        help_text = subprocess.run(['sh', str(launcher), '--help'], capture_output=True, text=True).stdout
        assert '--memory SIZE' in help_text
    print('flux-q9-arm64 --memory option checks passed')


def expect(process, marker, timeout=30):
    markers = marker if isinstance(marker, tuple) else (marker,)
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    data = bytearray()
    deadline = time.monotonic() + timeout
    while not any(m in data for m in markers):
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not selector.select(remaining):
            raise AssertionError(f'missing {marker!r}: {bytes(data)!r}')
        part = os.read(process.stdout.fileno(), 65536)
        if not part:
            raise AssertionError(f'QEMU exited while waiting for {marker!r}: {bytes(data)!r}')
        data.extend(part)
    selector.close()
    return bytes(data)


def free_bytes(arguments, size):
    process = subprocess.Popen(['sh', str(launcher), *arguments, '--readonly', '--memory', size],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        expect(process, PROMPTS)
        process.stdin.write(b'mfree\r')
        process.stdin.flush()
        output = expect(process, PROMPTS).decode(errors='replace')
    finally:
        process.kill()
        process.wait()
    match = re.search(r'free RAM:\s+([0-9.]+) (KB|MB|GB)', output)
    assert match, output
    return float(match.group(1)) * {'KB': 1 << 10, 'MB': MiB, 'GB': 1 << 30}[match.group(2)]


def boot_test(image, root, qemu, sizes):
    arguments = ['--image', str(image), '--root', str(root)] + (['--qemu', str(qemu)] if qemu else [])
    free = {size: free_bytes(arguments, size) for size in sizes}
    reference = sizes[0]

    def mib(size):
        return int(size[:-1]) * (1024 if size[-1] in 'Gg' else 1)

    for size, value in free.items():
        # mfree prints two decimals; allow its rounding only.
        expected = (mib(size) - mib(reference)) * MiB
        assert abs((value - free[reference]) - expected) < 0.02 * MiB, free
    print('flux-q9-arm64 boot: ' + ', '.join(f'--memory {s}: {v / MiB:.2f} MiB free' for s, v in free.items()))


parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
parser.add_argument('--image', type=Path)
parser.add_argument('--root', type=Path)
parser.add_argument('--qemu', type=Path)
parser.add_argument('--sizes', default='128M,64M,256M,512M')
args = parser.parse_args()
options_test()
if args.image or args.root:
    if not (args.image and args.root):
        parser.error('--image and --root are needed together')
    boot_test(args.image, args.root, args.qemu, args.sizes.split(','))
