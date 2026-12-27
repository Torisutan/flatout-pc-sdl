#!/usr/bin/env python3
"""Compares two recordings of trace.cpp bit by bit: compare.py A B. Shows the first step that differs, or how far they agree.
compare.py --wheels A B does it with two files of FO_WHEELS, A may end earlier, with --no-denormals behind them for
the PSP, compare.py --steps A prints the number of steps."""
import struct, sys

FIELDS = ('step', 'time', 'frame', 'twister', 'bodies hash', 'bodies', 'cars', 'rand')

def read(path):
    data = open(path, 'rb').read(); at = 0; rows = []
    while at + 32 <= len(data):
        head = struct.unpack_from('<8I', data, at); end = at + 32 + 104 * head[6]
        if end > len(data): break
        rows.append((head, data[at + 32:end])); at = end
    return rows

NUMBERS = ['axis %d%s' % (r, c) for r in range(3) for c in 'xyz'] + ['x', 'y', 'z', 'angle', 'turning speed', 'contact', 'load', 'force x', 'force y', 'force z', 'spring', 'spring speed']

# For the PSP, which has no numbers below 1.2e-38: they count as 0. The contact is a whole number.
def without_denormals(data):
    values = struct.unpack('<%dI' % (len(data) // 4), data)
    return struct.pack('<%dI' % len(values), *[v if v & 0x7F800000 or i % 21 == 14 else 0 for i, v in enumerate(values)])

def wheels(path):
    data = open(path, 'rb').read(); at = 0; rows = []
    while at + 8 <= len(data):
        step, cars = struct.unpack_from('<2I', data, at); end = at + 8 + 336 * cars
        if end > len(data): break
        rows.append((step, cars, data[at + 8:end])); at = end
    return rows

if sys.argv[1] == '--wheels':
    a, b = wheels(sys.argv[2]), wheels(sys.argv[3])
    for x, y in zip(a, b):
        if x == y: continue
        if '--no-denormals' in sys.argv: x, y = x[:2] + (without_denormals(x[2]),), y[:2] + (without_denormals(y[2]),)
        if x == y: continue
        print('step %d differs: %d and %d cars' % (x[0], x[1], y[1]))
        for i in range(min(len(x[2]), len(y[2])) // 84):
            p, q = x[2][84 * i:84 * i + 84], y[2][84 * i:84 * i + 84]
            bad = ['%s %.9g %.9g' % ((n,) + struct.unpack_from('<f', p, 4 * k) + struct.unpack_from('<f', q, 4 * k)) for k, n in enumerate(NUMBERS) if p[4 * k:4 * k + 4] != q[4 * k:4 * k + 4]]
            if bad: print('  car %d wheel %d: %s' % (i // 4, i % 4, ', '.join(bad)))
        sys.exit(1)
    print('wheels equal for %d steps (%d and %d recorded)' % (min(len(a), len(b)), len(a), len(b))); sys.exit(not a or len(b) < len(a))
if sys.argv[1] == '--steps': print(len(read(sys.argv[2]))); sys.exit()
a, b = read(sys.argv[1]), read(sys.argv[2])
for (h, x), (k, y) in zip(a, b):
    bad = [f for f, p, q in zip(FIELDS, h, k) if p != q and f != 'frame'] + ['car %d' % i for i in range(h[6]) if x[104 * i:104 * i + 104] != y[104 * i:104 * i + 104]]
    if bad: print('step %d (time %d) differs: %s' % (h[0], struct.unpack('<i', struct.pack('<I', h[1]))[0], ', '.join(bad))); sys.exit(1)
print('equal for %d steps (%d and %d recorded)' % (min(len(a), len(b)), len(a), len(b)))
if len(a) != len(b): sys.exit(1)
