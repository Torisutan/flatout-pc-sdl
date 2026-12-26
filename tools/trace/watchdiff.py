#!/usr/bin/env python3
"""watchdiff.py ORIGINAL PORT [N] [-a]: compares two files of FO_WATCH record by record and shows the first N records that differ, with the offsets of the
values. Numbers that are pointers in one of the files are left out. -a: also what the first arguments point to"""
import struct, sys, math

def read(path):
    d = open(path, 'rb').read(); o = 0
    while o + 64 <= len(d):
        h = struct.unpack_from('<5I', d, o); n = 64 + h[3] + 512
        if o + n > len(d): break
        x = d[o + 20:o + 32]; st = None
        if h[2]:
            if x[10:] == b'\0\0' or x[8:12] != b'\1\0\0\0':
                m, e = struct.unpack('<QH', x[:10]); st = math.ldexp(m, (e & 0x7FFF) - 16446) * (-1 if e >> 15 else 1) if (e & 0x7FFF) not in (0x7FFF,) else math.nan
            else: st = struct.unpack('<d', x[:8])[0]
        yield h, st, struct.unpack_from('<8I', d, o + 32), d[o + 64:o + 64 + h[3]], [d[o + 64 + h[3] + 64 * i:o + 128 + h[3] + 64 * i] for i in range(8)]
        o += n

def number(v): return struct.unpack('<f', struct.pack('<I', v))[0]
def plain(v): return v in (0, 0x80000000) or 1e-12 < abs(number(v)) < 1e12
def pointer(v): return 0x400000 <= v < 0x700000 or 0x56000000 <= v < 0x58000000 or v >= 0xF0000000
def diff(name, a, b):
    r = []
    for i in range(0, min(len(a), len(b)) & ~3, 4):
        x, y = struct.unpack_from('<I', a, i)[0], struct.unpack_from('<I', b, i)[0]
        if x != y and plain(x) and plain(y) and not (pointer(x) and pointer(y)): r.append('%s+%X: %.9g | %.9g' % (name, i, number(x), number(y)))
    return r

if __name__ == '__main__':
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 6; shown = count = 0; seen = {}; wrong = set(); entered = {}
    # -e: only calls that started with the same values; the exits that differ then are mistakes of this function or of one that it calls
    other = {r[0][:3]: r for r in read(sys.argv[2])}
    for a in read(sys.argv[1]):
        b = other.get(a[0][:3])
        if not b: continue
        count += 1
        r = diff('this', a[3], b[3])
        if not a[0][2]: entered[a[0][:2]] = len(r)
        if '-e' in sys.argv and (not a[0][2] or entered.get(a[0][:2])): continue
        if a[0][2] and a[1] is not None and b[1] is not None and a[1] != b[1] and abs(a[1] - b[1]) < 1e-3 * abs(a[1]): r.append('result: %.9g | %.9g' % (a[1], b[1]))
        for i in range(8 if '-a' in sys.argv else 0): r += diff('arg%d' % i, a[4][i], b[4][i])
        if r:
            k = (a[0][0], a[0][2]); seen[k] = seen.get(k, 0) + 1
            if shown < limit: print('%x call %d %s, %d values:' % (a[0][0], a[0][1], 'exit' if a[0][2] else 'entry', len(r)), '; '.join(r[:12])); shown += 1
    print(count, 'records compared, different:', ', '.join('%x %s %d' % (k[0], 'exit' if k[1] else 'entry', n) for k, n in seen.items()) or 'none')
