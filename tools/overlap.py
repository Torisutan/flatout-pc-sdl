#!/usr/bin/env python3
"""overlap.py BINARY: globals of the decompilation that lie inside another one in the exe.

In the exe they are the same memory. In the port they are two variables, and what is written to one never reaches the other. The addresses come from the
comments of the extern declarations, the sizes from BINARY, a 32 bit build of the port with -DORIGINAL_LAYOUT=ON."""
import os, re, subprocess, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sizes = {}
for line in subprocess.run(['nm', '-SC', sys.argv[1]], capture_output=True, text=True).stdout.split('\n'):
    m = re.match(r'[0-9a-f]+ ([0-9a-f]+) [BbDdRrVu] (.+)', line)
    if m: sizes[m[2]] = int(m[1], 16)
found = {}
for folder in ('include', 'src'):
    for name in sorted(os.listdir(os.path.join(ROOT, folder))):
        scope = ''
        for line in open(os.path.join(ROOT, folder, name), encoding='latin1'):
            m = re.match(r'(?:class|struct) (\w+)[^;]*$', line)
            if m: scope = m[1]
            m = re.match(r'\s*(extern|static)\b[^(]*?[\s*&](\w+)(?:\[[^;]*)?;\s*//.*?0x0*([4-9a-f][0-9a-f]{5})\b', line)
            if not m: continue
            full = m[2] if m[1] == 'extern' else scope + '::' + m[2]
            size = sizes.get(full) or sizes.get(m[2])
            if size: found[full] = (int(m[3], 16), size, folder + '/' + name)
rows = sorted((a, s, n, f) for n, (a, s, f) in found.items())
print(len(rows), 'globals with address and size')
for i, (a, s, n, f) in enumerate(rows):
    for b, t, m, g in rows[i + 1:]:
        if b >= a + s: break
        print('%x %s (%x bytes, %s) contains %x %s (%x bytes, %s) at +%x' % (a, n, s, f, b, m, t, g, b - a))
