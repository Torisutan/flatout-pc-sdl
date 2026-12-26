#!/usr/bin/env python3
"""calibrate.py ORIGINAL PORT: finds where the original has the object of each function. ORIGINAL is a recording with the place "?" in the list of
FO_WATCH, PORT one of the same functions with the place "m". Prints lines for the list: address, register and offset, how many words agree."""
import struct, sys
from watchdiff import read
def f(v): return struct.unpack('<f', struct.pack('<I', v))[0]
def same(x, y): return x == y or (0x2B8CBCCC < x & 0x7FFFFFFF < 0x5368D4A5 and 0x2B8CBCCC < y & 0x7FFFFFFF < 0x5368D4A5 and abs(f(x) - f(y)) <= 1e-3 * abs(f(x)))
port = {}
for h, _, _, this, _ in read(sys.argv[2]):
    if not h[2]: port.setdefault(h[0], struct.unpack('<%dI' % (len(this) // 4), this))
d = open(sys.argv[1], "rb").read(); o = 0; first = True; start = struct.unpack_from("<I", d)[0]
while o + 36 <= len(d):
    a = struct.unpack_from('<I', d, o)[0]
    if first or a == start:
        o += 64 + struct.unpack_from('<5I', d, o)[3] + 512; first = False; continue
    if o + 36 + 0x4000 > len(d): break
    best = []
    want = port.get(a)
    if want:
        idx = [i for i, w in enumerate(want) if w and not 0x56000000 <= w < 0x58000000 and not w >= 0xF0000000 and w != 0xffffffff][:40]
        for r in range(8):
            m = struct.unpack_from('<512I', d, o + 36 + 0x800 * r)
            for s in range(0, 0x1C1):
                n = sum(1 for i in idx if s + i < 512 and same(m[s + i], want[i]))
                if n: best.append((n, r, 0x700 - 4 * s))
        best.sort(key=lambda b: (-b[0], abs(b[2]))); reg = 'acdbie01'
        print('%x %s %d/%d' % (a, '%s%s' % (reg[best[0][1]], '-%x' % best[0][2] if best[0][2] else ''), best[0][0], len(idx)) if best else '%x ? 0/%d' % (a, len(idx)), ' '.join('%s-%x:%d' % (reg[b[1]], b[2], b[0]) for b in best[1:3]))
    else: print('%x not called in the port' % a)
    o += 36 + 0x4000
