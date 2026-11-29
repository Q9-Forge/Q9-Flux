#!/usr/bin/env python3
# -------------------------------------------------------------------------------------------------
# File:        make_test_flac.py
#
# Description: Makes the FLAC test files of tests/test_vs1053.c with the reference encoder
#              (flac, https://xiph.org/flac/, must be in PATH):
#                tests/data/tri48.flac   16 bit stereo 48 kHz, 4608 frames, triangle plus LCG
#                                        noise from integer arithmetic (the test computes the same
#                                        samples and compares bit for bit), block size 1152, -8
#                tests/data/sine96.flac  24 bit stereo 96 kHz, 0.25 s, 1 kHz sine at 1/4 full
#                                        scale in steps of 256 (wasted bits), both channels equal
#              Call from the vs1053 directory: python3 tools/make_test_flac.py
# Owner:       afoe / ada
# Version:     0.10
#
# Edition History
# --------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
# --------+-----+--------------------------------------------------------------------------+------
# 26-11-29| 0.10| Initial version                                                          | ada
# --------+-----+--------------------------------------------------------------------------+------
import math
import os
import subprocess
import tempfile


def tri48():
    """Same formula as tri48_sample() in tests/test_vs1053.c."""
    x = 1
    out = bytearray()
    for i in range(4608):
        x = (x * 1103515245 + 12345) & 0xFFFFFFFF
        t = i % 200
        v = t if t < 100 else 200 - t
        left = v * 600 - 30000 + ((x >> 16) & 0x3F) - 32
        right = (100 - v) * 300 - 15000 + ((x >> 8) & 0x3F) - 32
        out += left.to_bytes(2, 'little', signed=True) + right.to_bytes(2, 'little', signed=True)
    return out


def sine96():
    out = bytearray()
    for i in range(24000):
        s = int(round(math.sin(2 * math.pi * 1000 * i / 96000) * 8192)) * 256
        out += s.to_bytes(3, 'little', signed=True) * 2
    return out


def encode(pcm, bps, rate, opts, name):
    with tempfile.NamedTemporaryFile(suffix='.raw', delete=False) as f:
        f.write(pcm)
        raw = f.name
    try:
        subprocess.run(['flac', '-s', '-f', *opts, '--force-raw-format', '--endian=little',
                        '--sign=signed', '--channels=2', '--bps=%d' % bps,
                        '--sample-rate=%d' % rate, '-o', name, raw], check=True)
    finally:
        os.unlink(raw)


encode(tri48(), 16, 48000, ['-8', '-b', '1152', '--no-padding'], 'tests/data/tri48.flac')
encode(sine96(), 24, 96000, ['-5'], 'tests/data/sine96.flac')
