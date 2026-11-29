#!/usr/bin/env python3
# File:   make_test_mod.py
# Owner:  afoe / ada
# Desc.:  Writes test.mod, the test tune for the OS-9 MOD player modplay on the GF1: own samples
#         (square lead, saw bass, kick, hi-hat, triangle pad), two 4-channel patterns over Am-F-C-G
#         with the effects 0 (arpeggio), 3 (tone portamento), 4 (vibrato), A (volume slide),
#         C (volume), D (pattern break in row 48 of pattern 1), F (speed 6), EC (note cut),
#         E9 (retrigger). Length: 113 rows x 6 ticks x 20 ms = 13.56 s.
# Call:   python3 tools/make_test_mod.py test.mod
import math
import random
import struct
import sys

random.seed(9)
NAMES = ['C-', 'C#', 'D-', 'D#', 'E-', 'F-', 'F#', 'G-', 'G#', 'A-', 'A#', 'B-']
TAB = [856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453, 428, 404, 381, 360, 339, 320,
       302, 285, 269, 254, 240, 226, 214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113]
P = {f'{n}{o + 1}': TAB[o * 12 + i] for o in range(3) for i, n in enumerate(NAMES)}


def s8(v):
    return max(-128, min(127, int(round(v))))


LEAD = [64 if i < 16 else -64 for i in range(32)]
BASS = [s8(-90 + 180 * i / 31) for i in range(32)]
KICK = [s8(120 * math.exp(-i / 500) * math.sin(2 * math.pi * sum(1.0 / (8 + j / 60.0) for j in range(i))))
        for i in range(2000)]
HAT = [s8(90 * math.exp(-i / 120) * random.uniform(-1, 1)) for i in range(600)]
PAD = [s8(100 * (1 - abs(2 * (i / 64.0) - 1) * 2)) for i in range(64)]
SAMPLES = [('lead', LEAD, 40, 0, 32), ('bass', BASS, 64, 0, 32), ('kick', KICK, 64, 0, 0),
           ('hat', HAT, 40, 0, 0), ('pad', PAD, 32, 0, 64)]


def note(per=0, s=0, eff=0, par=0):
    return bytes([(s & 0xF0) | (per >> 8), per & 0xFF, ((s & 0x0F) << 4) | eff, par])


def pattern(bars, lead_line, extra):
    rows = [[note()] * 4 for _ in range(64)]
    for b, (root, quality) in enumerate(bars):
        r0 = b * 16
        arp = 0x37 if quality == 'm' else 0x47
        for k in range(4):
            rows[r0 + k * 4][0] = note(P[root + '1'], 2, 0xC, 64 if k == 0 else 48)
        rows[r0][2] = note(P[root + '2'], 5, 0x0, arp)
        for k in range(1, 15):
            rows[r0 + k][2] = note(0, 0, 0x0, arp)
        rows[r0 + 15][2] = note(0, 0, 0xA, 0x04)
        for k in (0, 8):
            rows[r0 + k][3] = note(P['C-2'], 3)
        for k in (4, 12):
            rows[r0 + k][3] = note(P['C-3'], 4, 0xE, 0xC3)
    for r, n in lead_line:
        rows[r][1] = n
    for r, c, n in extra:
        rows[r][c] = n
    return b''.join(b''.join(row) for row in rows)


def main(path):
    lead0 = [(0, note(P['E-3'], 1)), (3, note(P['D-3'], 1)), (6, note(P['C-3'], 1)),
             (8, note(P['A-2'], 1, 4, 0x46)), (16, note(P['C-3'], 1)), (20, note(P['A-2'], 1)),
             (24, note(P['F-2'], 1, 4, 0x46)), (32, note(P['E-3'], 1)), (36, note(P['G-3'], 1)),
             (40, note(P['E-3'], 1)), (44, note(P['C-3'], 1, 4, 0x34)), (48, note(P['D-3'], 1)),
             (52, note(P['B-2'], 1)), (56, note(P['G-2'], 1, 0xA, 0x02))]
    lead1 = [(0, note(P['A-2'], 1)), (2, note(P['E-3'], 0, 3, 0x08)), (16, note(P['F-3'], 1, 4, 0x58)),
             (32, note(P['G-3'], 1)), (34, note(P['C-3'], 0, 3, 0x10)), (40, note(0, 0, 0xA, 0x03))]
    extra0 = [(0, 3, note(P['C-2'], 3, 0xF, 0x06))]
    extra1 = [(44, 3, note(P['C-3'], 4, 0xE, 0x93)), (48, 1, note(0, 0, 0xD, 0x00))]
    bars = [('A-', 'm'), ('F-', ''), ('C-', ''), ('G-', '')]
    hdr = bytearray(b'Q9 GF1 Test'.ljust(20, b'\0'))
    for i in range(31):
        if i < len(SAMPLES):
            name, data, vol, ls, ll = SAMPLES[i]
            hdr += name.encode().ljust(22, b'\0') + struct.pack('>HBBHH', len(data) // 2, 0, vol, ls // 2,
                                                                max(ll // 2, 1))
        else:
            hdr += b'\0' * 22 + struct.pack('>HBBHH', 0, 0, 0, 0, 1)
    hdr += bytes([2, 127]) + bytes([0, 1] + [0] * 126) + b'M.K.'
    out = bytes(hdr) + pattern(bars, lead0, extra0) + pattern(bars, lead1, extra1)
    out += b''.join(bytes(v & 0xFF for v in d) for _, d, _, _, _ in SAMPLES)
    with open(path, 'wb') as f:
        f.write(out)


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else 'test.mod')
