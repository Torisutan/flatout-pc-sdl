#!/usr/bin/env python3
"""x87.py EXE ADDRESS [END]: the floating point of a function of the original as formulas, in the order in which it calculates.

The compiler of the original changed the order of sums and products, and the last bit of a result depends on it. Every store is one line, a value that
goes on in a register keeps its formula. {..} marks a function whose result is not rounded to single precision before the next operation (sin, cos, atan
and the like; sqrt is rounded). L.. are locals (offset from the stack pointer at the start, args are A4, A8, ..). Needs objdump."""
import re, struct, subprocess, sys

def sections(d):
    pe = struct.unpack_from('<I', d, 60)[0]; n, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
    for i in range(n):
        _, va, rs, ro = struct.unpack_from('<4I', d, pe + 24 + opt + 40 * i + 8); yield 0x400000 + va, rs, ro

class Lift:
    def __init__(s, exe): s.exe = exe; s.d = open(exe, 'rb').read(); s.sec = list(sections(s.d))
    def bytes(s, a, n):
        for va, rs, ro in s.sec:
            if va <= a < va + rs: return s.d[ro + a - va:ro + a - va + n]
    def const(s, a, size):
        b = s.bytes(a, size)
        return None if not b or a < 0x631000 or a >= 0x678000 else '%.9g' % struct.unpack('<f' if size == 4 else '<d', b)[0]
    def code(s, start, end):
        t = subprocess.run(['objdump', '-d', '-M', 'intel', '--no-show-raw-insn', '--start-address=%d' % start, '--stop-address=%d' % end, s.exe], capture_output=True, text=True).stdout
        for l in t.split('\n'):
            m = re.match(r'\s+([0-9a-f]+):\s+(\S+)\s*(.*)', l)
            if m: yield int(m[1], 16), m[2], m[3].split('#')[0].split('<')[0].strip()
    def name(s, op, esp, regs):
        m = re.match(r'(?:(\w+) PTR )?(?:ds:)?(?:\[(.*)\]|(0x[0-9a-f]+))$', op)
        if not m: return op
        size = {'DWORD': 4, 'QWORD': 8}.get(m[1], 4); e = m[2] or m[3]
        if re.match(r'0x[0-9a-f]+$', e): return s.const(int(e, 16), size) or 'g_' + e[2:]
        a = re.match(r'esp(?:([+-])(0x[0-9a-f]+))?$', e)
        if a and esp is not None:
            o = esp + (int(a[2], 16) if a[2] else 0) * (-1 if a[1] == '-' else 1); return 'A%x' % o if o > 0 else 'L%x' % -o
        b = re.match(r'(\w+)(?:([+-])(0x[0-9a-f]+))?$', e)
        if b and b[1] in regs:
            base, o = regs[b[1]]; o += (int(b[3], 16) if b[3] else 0) * (-1 if b[2] == '-' else 1)
            return ('A%x' % o if o > 0 else 'L%x' % -o) if base == 'esp' else '%s[%x]' % (base, o) if o >= 0 else '%s[-%x]' % (base, -o)
        return '[' + e.replace('0x', '') + ']' + ('q' if size == 8 else '')
    def lift(s, start, end=None):
        ins = []; far = start
        for a, m, o in s.code(start, end or start + 0x4000):
            ins.append((a, m, o))
            t = re.match(r'0x([0-9a-f]+)$', o)
            if m[0] == 'j' and t and start <= int(t[1], 16) < start + 0x4000: far = max(far, int(t[1], 16))
            if not end and (m.startswith('ret') or (m == 'jmp' and (not t or int(t[1], 16) < start or int(t[1], 16) > a + 0x4000))) and a >= far: break
        targets = {int(o, 16) for _, m, o in ins if m[0] == 'j' and re.match(r'0x[0-9a-f]+$', o)}
        st = []; esp = 0; regs = {}; saved = {}; out = []; cmp = None; call = 0; dead = False
        def pop(): return st.pop() if st else '?'
        def ref(o): i = int(o[3]) if len(o) > 2 else 0; return -1 - i
        def get(o):
            if o.startswith('st'): return st[ref(o)] if len(st) >= -ref(o) else '?'
            return s.name(o, esp, regs)
        for a, m, o in ins:
            if a in targets:
                if a in saved and dead: st, esp, regs = list(saved[a][0]), saved[a][1], dict(saved[a][2])
                elif a in saved and saved[a][0] != st: out.append('      | on the other way: ' + ' ; '.join(saved[a][0]))
                regs = {k: v for k, v in regs.items() if v[0] == 'esp' and False}; out.append('%x:' % a)
            dead = False; p = [x.strip() for x in o.split(',')] if o else []
            if m[0] == 'f':
                k = m
                if k == 'fld': st.append(get(p[0]))
                elif k in ('fld1', 'fldz', 'fldpi'): st.append({'fld1': '1', 'fldz': '0', 'fldpi': '{pi}'}[k])
                elif k == 'fild': st.append('int(%s)' % get(p[0]))
                elif k in ('fst', 'fstp'):
                    if p[0].startswith('st'):
                        if len(st) >= -ref(p[0]): st[ref(p[0])] = st[-1]
                        if k == 'fstp': pop()
                    else:
                        out.append('  %x  %s = %s' % (a, get(p[0]), st[-1] if st else '?'))
                        if k == 'fstp': pop()
                elif k in ('fistp', 'fist'): out.append('  %x  %s = round(%s)' % (a, get(p[0]), st[-1] if st else '?')); k == 'fistp' and pop()
                elif k == 'fxch':
                    i = ref(p[0] if p else 'st(1)')
                    if len(p) == 2: i = ref(p[1])
                    if len(st) >= -i: st[-1], st[i] = st[i], st[-1]
                elif k in ('fchs', 'fabs', 'fsqrt', 'fsin', 'fcos', 'frndint'):
                    f = {'fchs': '-%s', 'fabs': 'abs(%s)', 'fsqrt': 'sqrt(%s)', 'fsin': '{sin(%s)}', 'fcos': '{cos(%s)}', 'frndint': 'rint(%s)'}[k]; st.append(f % pop())
                elif k == 'fpatan': x = pop(); y = pop(); st.append('{atan(%s / %s)}' % (y, x) if x != '1' else '{atan(%s)}' % y)
                elif k == 'fsincos': x = pop(); st.append('{sin(%s)}' % x); st.append('{cos(%s)}' % x)
                elif re.match(r'f(i?)(add|mul|sub|div)(r?)(p?)$', k):
                    _, op, r, pp = re.match(r'f(i?)(add|mul|sub|div)(r?)(p?)$', k).groups(); sign = {'add': '+', 'mul': '*', 'sub': '-', 'div': '/'}[op]
                    if len(p) == 2: d, x = p
                    else: d, x = 'st', p[0]
                    A, B = get(d), get(x)
                    if k[1] == 'i': B = 'int(%s)' % B
                    if r: A, B = B, A
                    v = '(%s %s %s)' % (A, sign, B)
                    if len(st) >= -ref(d): st[ref(d)] = v
                    if pp: pop()
                elif k.startswith('fcom') or k.startswith('fucom') or k in ('ftst', 'ficom', 'ficomp'):
                    cmp = '%s ? %s' % (st[-1] if st else '?', get(p[-1]) if p else '0' if k == 'ftst' else st[-2] if len(st) > 1 else '?')
                    out.append('  %x  compare %s' % (a, cmp))
                    for _ in range(2 if k.endswith('pp') else 1 if k.endswith('p') else 0): pop()
                elif k in ('fnstsw', 'fldcw', 'fnstcw', 'fwait'): pass
                else: out.append('  %x  %s %s ??' % (a, m, o))
                continue
            if m == 'push':
                esp -= 4
                if p[0].startswith('0x') and s.exe: out.append('  %x  push %s' % (a, p[0] if int(p[0], 16) < 0x30000000 else '%.9g' % struct.unpack('<f', struct.pack('<I', int(p[0], 16)))[0]))
            elif m == 'pop': esp += 4; regs.pop(p[0], None)
            elif m in ('sub', 'add') and p[0] == 'esp' and p[1].startswith('0x'): esp += int(p[1], 16) * (1 if m == 'add' else -1)
            elif m == 'test' and p[0] == 'ah': out.append('  %x      test %s' % (a, p[1]))
            elif m[0] == 'j':
                t = int(o, 16) if re.match(r'0x[0-9a-f]+$', o) else None; out.append('  %x  %s %s' % (a, m, o))
                if t: saved.setdefault(t, (list(st), esp, dict(regs)))
                dead = m == 'jmp'
                if dead and t is None: pass
            elif m == 'call': out.append('  %x  call %s   st: %s' % (a, o, ' ; '.join(st))); [regs.pop(r, None) for r in ('eax', 'ecx', 'edx')]; call += 1
            elif m == 'lea' and re.match(r'e\w\w$', p[0]):
                n = re.match(r'\[(\w+)(?:([+-])(0x[0-9a-f]+))?\]$', p[1]); regs.pop(p[0], None) if not n or n[1] != p[0] else None
                if n:
                    v = (int(n[3], 16) if n[3] else 0) * (-1 if n[2] == '-' else 1)
                    if n[1] == 'esp': regs[p[0]] = ('esp', esp + v)
                    elif n[1] in regs: regs[p[0]] = (regs[n[1]][0], regs[n[1]][1] + v)
                    elif n[1] != p[0]: regs[p[0]] = (n[1], v)
                for r in [r for r, v in regs.items() if v[0] == p[0] and r != p[0]]: regs.pop(r)
            elif m == 'mov' and p[0].startswith(('DWORD', 'ds:')):
                n = s.name(p[0], esp, regs); v = p[1]
                if v.startswith('0x') and int(v, 16) > 0x30000000: v = '%.9g' % struct.unpack('<f', struct.pack('<I', int(v, 16)))[0]
                if v in regs and regs[v][0] == 'mem': v = regs[v][1]
                saved_mem[n] = regs.get(p[1]) if False else None; out.append('  %x  %s := %s' % (a, n, v))
                mem[n] = regs.get(p[1]) or (p[1], 0)
            elif m == 'mov' and re.match(r'e\w\w$', p[0]):
                for r in [r for r, v in regs.items() if v[0] == p[0] and r != p[0]]: regs.pop(r)
                n = s.name(p[1], esp, regs); regs.pop(p[0], None)
                if p[1].startswith('DWORD') or p[1].startswith('ds:'):
                    if n in mem and mem[n]: regs[p[0]] = mem[n] if mem[n][0] != p[0] else regs.get(p[0]) or (p[0], 0)
                    else: regs[p[0]] = (n, 0)
                elif p[1] in regs: regs[p[0]] = regs[p[1]]
                elif p[1] == 'esp': regs[p[0]] = ('esp', esp)
                elif re.match(r'e\w\w$', p[1]): regs[p[0]] = (p[1], 0)
            elif m == 'and' and p[0] == 'esp': pass
            elif p and re.match(r'e\w\w$', p[0]) and m in ('xor', 'add', 'sub', 'inc', 'dec', 'imul', 'shl', 'neg', 'and', 'or', 'movzx'):
                regs.pop(p[0], None)
                if m == 'add' and False: pass
            elif m.startswith('ret'): out.append('  %x  ret   st: %s' % (a, ' ; '.join(st)))
        return out
mem = {}; saved_mem = {}
if __name__ == '__main__':
    print('\n'.join(Lift(sys.argv[1]).lift(int(sys.argv[2], 16), int(sys.argv[3], 16) if len(sys.argv) > 3 else None)))
