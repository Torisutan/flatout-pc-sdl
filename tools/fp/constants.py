#!/usr/bin/env python3
"""constants.py flatout.exe BINARY: float constants of the exe that the port has almost, but not exactly.

The compiler works out expressions like 1.0f - 0.65f, so the constant in the exe can be one bit away from the literal somebody would write for it.
BINARY is a build of the port with -O0 -g (nothing expanded inline, 32 bit). A constant is reported when a function of the exe reads it, the same
function of the port doesn't, and the port reads one there that is almost the same."""
import os, re, struct, subprocess, sys
import bisect

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..', '..')

def sections(data):
    pe = struct.unpack_from('<I', data, 0x3C)[0]; n = struct.unpack_from('<H', data, pe + 6)[0]; o = pe + 24 + struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 52)[0]
    return [(base + v, min(s, r) or s, p) for v, s, r, p in ((struct.unpack_from('<I', data, o + 40 * i + 12)[0], struct.unpack_from('<I', data, o + 40 * i + 8)[0],
        struct.unpack_from('<I', data, o + 40 * i + 16)[0], struct.unpack_from('<I', data, o + 40 * i + 20)[0]) for i in range(n))]

def run(*a): return subprocess.run(a, capture_output=True, text=True, errors='replace').stdout

exe, binary = sys.argv[1:3]
data = open(exe, 'rb').read(); parts = sections(data)
def read(address, size):
    for v, s, p in parts:
        if v <= address < v + s: return data[p + address - v:p + address - v + size]

names = {}                                                              # source line of each function
for folder in ('src', 'include'):
    for name in sorted(os.listdir(os.path.join(ROOT, folder))):
        lines = open(os.path.join(ROOT, folder, name), encoding='latin1').read().split('\n') if name.endswith(('.cpp', '.h')) else []
        for i, line in enumerate(lines):
            m = re.match(r'// FUNCTION: FLATOUT 0x0*([0-9a-f]+)', line, re.I)
            if m:
                k = i + 1
                while k < len(lines) and (lines[k].startswith('//') or not lines[k].strip()): k += 1
                names[int(m[1], 16)] = (name, k + 1)

FLOAT = re.compile(r'\b(f(?:ld|add|sub|subr|mul|div|divr|com|comp|st|stp))\s+(DWORD|QWORD) PTR ds:0x([0-9a-f]+)')
starts = sorted(names); exact = {}
low, high = starts[0], starts[-1] + 0x4000
text = run('objdump', '-d', '-M', 'intel', '--no-show-raw-insn', '--start-address=%#x' % low, '--stop-address=%#x' % high, exe)
def const(address, wide):
    raw = read(address, 8 if wide else 4)
    return struct.unpack('<d' if wide else '<f', raw)[0] if raw and len(raw) == (8 if wide else 4) else None
for line in text.split('\n'):
    m = FLOAT.search(line)
    if not m or m[1].startswith('fst'): continue
    here = int(line.split(':')[0], 16); f = starts[bisect.bisect_right(starts, here) - 1]
    a = int(m[3], 16)
    if not any(v <= a < v + s for v, s, p in parts): continue
    exact.setdefault(f, {})[const(a, m[2] == 'QWORD')] = here

# the port: functions by the line where they start
lines = {}
current = None
dump = run('objdump', '-d', '-l', '-M', 'intel', '--no-show-raw-insn', '-j', '.text', binary)
where = {}
table = run('readelf', '-SW', binary); secs = [(int(m[2], 16), int(m[3], 16), int(m[4], 16)) for m in re.finditer(r'\] (\.rodata\S*|\.data\S*)\s+\S+\s+([0-9a-f]+) ([0-9a-f]+) ([0-9a-f]+)', table)]
image = open(binary, 'rb').read()
def value(address, size):
    for v, o, s in secs:
        if v <= address and address + size <= v + s: return struct.unpack('<d' if size == 8 else '<f', image[o + address - v:o + address - v + size])[0]
m = re.search(r'([0-9a-f]+)\s+\d+ \w+\s+\w+\s+\w+\s+\S+ _GLOBAL_OFFSET_TABLE_', run('readelf', '-sW', binary)); table = int(m[1], 16) if m else 0
byline = {v: k for k, v in names.items()}
have = {}; f = None; fresh = False
for line in dump.split('\n'):
    if re.match(r'^[0-9a-f]+ <', line): f = None; fresh = True; continue
    m = re.match(r'^\S*/([^/\s]+):(\d+)', line)
    if m:
        if fresh:
            for d in (0, -1, 1, -2, 2):
                if (m[1], int(m[2]) + d) in byline: f = byline[m[1], int(m[2]) + d]; break
        fresh = False; continue
    if f is None: continue
    for m in re.finditer(r'\[e..([+-]0x[0-9a-f]+)\]', line):
        # position independent: relative to the table of offsets
        for size in (4, 8):
            v = value(table + int(m[1], 16), size)
            if v is not None: have.setdefault(f, set()).add(v)
    for m in re.finditer(r'0x([0-9a-f]{6,8})\b', line):
        for size in (4, 8):
            v = value(int(m[1], 16), size)
            if v is not None: have.setdefault(f, set()).add(v)
        # a float that is moved as an integer
        have.setdefault(f, set()).add(struct.unpack('<f', struct.pack('<I', int(m[1], 16)))[0])

number = 0
for f in starts:
    mine = have.get(f)
    if not mine: continue
    for c, at in sorted(exact.get(f, {}).items(), key=lambda x: x[1]):
        if c is None or c == 0 or c != c or c in mine or -c in mine: continue
        close = [v for v in mine if v == v and v and abs(abs(v) - abs(c)) < 3e-6 * abs(c)]
        if not close and '-a' in sys.argv: print('%x %s  at %x: exe %.9g, port nothing close' % (f, names[f][0], at, c))
        if close: number += 1; print('%x %s  at %x: exe %.9g, port %s' % (f, names[f][0], at, c, ', '.join('%.9g' % v for v in close)))
print(len(have), 'functions with constants in the port,', number, 'constants differ slightly')
