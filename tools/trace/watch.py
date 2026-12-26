# Saves what tools/trace saves with FO_WATCH, but of the port. Runs in gdb, best with a build with -O0 -g:
#   gdb -q -batch -x watch.py --args flatout --data FOLDER      with FO_WATCH and FO_WATCH_OUT set as for the original
# A fifth column is added to the address of the object, for a member that lies elsewhere than in the original (the strings have another size).
# FO_WATCH_STEP=N: nothing is saved before step N - 1 begins, also in the original.
# FO_WATCH_FORCE=file of the original: at each entry the object gets the values of the original, so that every function is tested alone.
import gdb, os, re, struct
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src')

def places():
    found = {}
    for name in sorted(os.listdir(ROOT)):
        lines = open(os.path.join(ROOT, name), encoding='latin1').read().split('\n')
        for i, line in enumerate(lines):
            m = re.match(r'// FUNCTION: FLATOUT 0x0*([0-9a-f]+)', line)
            if m:
                k = i + 1
                while lines[k].startswith('//') or not lines[k].strip(): k += 1
                found[int(m[1], 16)] = (name, k + 1)
    return found

def entry(place):
    for _, sals in [gdb.decode_line('%s:%d' % place)]:
        block = gdb.block_for_pc(sals[0].pc)
        while block.function is None: block = block.superblock
        return block.start

for c in ('set pagination off', 'set confirm off', 'set debuginfod enabled off', 'handle SIGPIPE nostop noprint', 'break main', 'run', 'delete'): gdb.execute(c, to_string=True)
P = places(); W = []
for line in open(os.environ['FO_WATCH']):
    f = line.split()
    if f: W.append([int(f[0], 16), f[1][0] != 's', int(f[2], 16), int(f[3], 16), 0, entry(P[int(f[0], 16)]), int(f[4], 16) if len(f) > 4 else 0])
import atexit; out = open(os.environ['FO_WATCH_OUT'], 'wb'); atexit.register(out.close); inf = gdb.selected_inferior()

def memory(address, size):
    if address < 0x10000: return bytes(size)
    try: return bytes(inf.read_memory(address, size))
    except gdb.MemoryError: return bytes(size)
def save(w, hit, leaving, obj, args):
    eax = int(gdb.parse_and_eval('(unsigned)$eax')) if leaving else 0
    st = struct.pack('<d', float(gdb.parse_and_eval('$st0'))) + b'\1\0\0\0' if leaving else bytes(12)
    out.write(struct.pack('<5I', w[0], hit, leaving, w[2], eax) + st + struct.pack('<8I', *args) + memory(obj, w[2]) + b''.join(memory(a, 64) for a in args))

def originals():
    d = open(os.environ['FO_WATCH_FORCE'], 'rb').read(); o = 0; r = {}
    while o + 64 <= len(d):
        h = struct.unpack_from('<5I', d, o)
        if not h[2]: r[h[0], h[1]] = d[o + 64:o + 64 + h[3]]
        o += 64 + h[3] + 512
    return r
def plain(v): return v in (0, 0x80000000) or 0x2B8CBCCC < v & 0x7FFFFFFF < 0x5368D4A5 and not 0x56000000 <= v < 0x58000000
def number(v): return struct.unpack('<f', struct.pack('<I', v))[0]
def near(x, y): return x == y or abs(number(x) - number(y)) <= 0.02 * abs(number(x)) + 1e-4
def force(w, hit, obj):
    want = O.get((w[0], hit))
    if not want: return
    have = memory(obj, w[2])
    # another call than in the original (it expands some calls inline)? Then nothing fits
    a = struct.unpack('<%dI' % (len(want) // 4), want); b = struct.unpack('<%dI' % (len(want) // 4), have)
    pairs = [(x, y) for x, y in zip(a, b) if (x or y) and plain(x) and plain(y)]
    if sum(1 for x, y in pairs if near(x, y)) * 2 < len(pairs): return
    for i in range(0, len(want) & ~3, 4):
        x, y = want[i:i + 4], have[i:i + 4]
        if x != y and plain(int.from_bytes(x, 'little')) and plain(int.from_bytes(y, 'little')): inf.write_memory(obj + i, x)
O = originals() if os.environ.get('FO_WATCH_FORCE') else {}

entries = {w[5]: w for w in W}; returns = []; armed = False; points = {}
def add(address):
    if address not in points: points[address] = [gdb.Breakpoint('*%d' % address, internal=True), 0]
    points[address][1] += 1
def drop(address):
    points[address][1] -= 1
    if not points[address][1]: points.pop(address)[0].delete()
if int(os.environ.get('FO_WATCH_STEP', 0)):
    # the same place as in the original: behind PortBeforeStep of the step before
    gdb.execute('break PortBeforeStep if s_step == %d' % (int(os.environ['FO_WATCH_STEP']) - 1), to_string=True); gdb.execute('continue', to_string=True); gdb.execute('delete', to_string=True)
add(W[0][5])
while True:
    try:
        gdb.execute('continue', to_string=True); pc = int(gdb.parse_and_eval('(unsigned)$pc')); sp = int(gdb.parse_and_eval('(unsigned)$esp'))
    except gdb.error: break
    if returns and returns[-1][0] == pc and sp > returns[-1][1]:
        _, _, w, hit, obj, args = returns.pop(); save(w, hit, 1, obj, args); drop(pc)
        if armed and not returns and all(w[4] >= w[3] for w in W): break
    w = entries.get(pc)
    if w:
        if not armed:
            armed = True
            for o in W[1:]: add(o[5])
        if w[4] < w[3]:
            s = struct.unpack('<10I', memory(sp, 40)); obj, args = (s[1] + w[6], s[2:10]) if w[1] else (0, s[1:9])
            if O and obj: force(w, w[4], obj)
            save(w, w[4], 0, obj, args); returns.append((s[0], sp, w, w[4], obj, args)); w[4] += 1; add(s[0])
        if w[4] >= w[3]: drop(pc); del entries[pc]
out.close(); gdb.execute('kill', to_string=True)
