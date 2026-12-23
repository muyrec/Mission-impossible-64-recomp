"""Creates forwarding headers in tools/mingw-case-shim for Windows headers that code includes
with different capitalisation than the MinGW-w64 files (run with the build log, or header names)."""
import os, re, sys
INC = '/usr/x86_64-w64-mingw32/include'
SHIM = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mingw-case-shim')
lower = {}
for dp, dn, fn in os.walk(INC):
    for f in fn:
        rel = os.path.relpath(os.path.join(dp, f), INC)
        lower.setdefault(rel.lower(), rel)
names = set()
for a in sys.argv[1:]:
    if os.path.isfile(a):
        names |= set(re.findall(r"fatal error: '([^']+)' file not found", open(a, errors='replace').read()))
    else:
        names.add(a)
os.makedirs(SHIM, exist_ok=True)
for n in sorted(names):
    real = lower.get(n.lower())
    if not real or real == n:
        print('no MinGW header for', n); continue
    path = os.path.join(SHIM, n); os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'w').write('#pragma once\n#include <%s>\n' % real.replace(os.sep, '/'))
    print(n, '->', real)
