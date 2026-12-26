#!/usr/bin/env python3
"""Finds the casts from floating point to integers in the game code that do not round like the original (see Rounded in port/include/exact.h).

usage: rounded.py [-w] BUILD    BUILD: a build directory of clang with compile_commands.json (cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)
-w writes "(Rounded)" in front of the values that are cast. Conversions without a cast and those inside of macros are only listed.
"""
import concurrent.futures, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QUERY = ['set output diag', 'set bind-root true', 'set traversal AsIs', 'm castExpr(hasCastKind("CK_FloatingToIntegral"))']


def find(name):
    command = ['clang-query', '-p', build, name] + [a for q in QUERY for a in ('-c', q)]
    result = subprocess.run(command, capture_output=True, text=True, errors='replace')
    places = re.findall(r'^(/\S+?):(\d+):(\d+): note: "root" binds here', result.stdout, re.M)
    if 'matches.' not in result.stdout and 'match.' not in result.stdout:
        sys.exit('%s: %s%s' % (name, result.stdout[-500:], result.stderr[-2000:]))
    return {(os.path.realpath(f), int(l), int(c)) for f, l, c in places}


write = '-w' in sys.argv
build = [a for a in sys.argv[1:] if a != '-w'][0]
names = sorted(os.path.join(ROOT, 'src', n) for n in os.listdir(os.path.join(ROOT, 'src')) if n.endswith('.cpp'))
places = set()
with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
    for found in pool.map(find, names):
        places |= found
texts = {}
open_places = 0
for name, line, column in sorted(places, reverse=True):
    if not name.startswith(ROOT + os.sep) or name.endswith('exact.h'):
        continue
    lines = texts.setdefault(name, open(name, encoding='latin1', newline='').read().split('\n'))
    text = lines[line - 1]
    # clang counts bytes, and so does latin1
    before, after = text[:column - 1], text[column - 1:]
    if before.endswith('(Rounded)') or after.startswith('(Rounded)'):
        continue
    if write and re.search(r'\((unsigned |signed )?(int|char|short|DWORD)\)$', before) and not re.match(r'[A-Z_]{4,}\(', after):
        lines[line - 1] = before + '(Rounded)' + after
        continue
    open_places += 1
    print('%s:%d:%d: %s' % (os.path.relpath(name, ROOT), line, column, text.strip()[:160]))
if write:
    for name, lines in texts.items():
        open(name, 'w', encoding='latin1', newline='').write('\n'.join(lines))
print('%d places do not round' % open_places)
sys.exit(open_places > 0)
