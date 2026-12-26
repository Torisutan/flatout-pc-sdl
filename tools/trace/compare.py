#!/usr/bin/env python3
"""Compares two recordings of trace.cpp bit by bit: compare.py A B. Shows the first step that differs, or how far they agree.
compare.py --steps A prints the number of steps."""
import struct, sys

FIELDS = ('step', 'time', 'frame', 'twister', 'bodies hash', 'bodies', 'cars', 'rand')

def read(path):
    data = open(path, 'rb').read(); at = 0; rows = []
    while at + 32 <= len(data):
        head = struct.unpack_from('<8I', data, at); end = at + 32 + 104 * head[6]
        if end > len(data): break
        rows.append((head, data[at + 32:end])); at = end
    return rows

if sys.argv[1] == '--steps': print(len(read(sys.argv[2]))); sys.exit()
a, b = read(sys.argv[1]), read(sys.argv[2])
for (h, x), (k, y) in zip(a, b):
    bad = [f for f, p, q in zip(FIELDS, h, k) if p != q and f != 'frame'] + ['car %d' % i for i in range(h[6]) if x[104 * i:104 * i + 104] != y[104 * i:104 * i + 104]]
    if bad: print('step %d (time %d) differs: %s' % (h[0], struct.unpack('<i', struct.pack('<I', h[1]))[0], ', '.join(bad))); sys.exit(1)
print('equal for %d steps (%d and %d recorded)' % (min(len(a), len(b)), len(a), len(b)))
if len(a) != len(b): sys.exit(1)
