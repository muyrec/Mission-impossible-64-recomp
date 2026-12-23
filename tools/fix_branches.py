#!/usr/bin/env python3
"""Run N64Recomp repeatedly; when a function branches outside itself (shared tail code),
extend it to cover the target function. Overlapping copies are fine for the recompiler."""
import re, subprocess, sys
SYMS = 'mi64.us.syms.toml'
pat = re.compile(r'\{ name = "([^"]+)", vram = 0x([0-9A-F]+), size = 0x([0-9A-F]+) \}')
for it in range(500):
    txt = open(SYMS).read()
    funcs = [(m.group(1), int(m.group(2), 16), int(m.group(3), 16)) for m in pat.finditer(txt)]
    r = subprocess.run(['../tools/N64Recomp/build/N64Recomp', 'mi64.us.toml'], capture_output=True, text=True)
    log = r.stdout + r.stderr
    m = re.search(r'Unhandled branch in (\S+) at 0x([0-9A-F]+) to 0x([0-9A-F]+)', log)
    if not m:
        print('iterations', it, 'exit', r.returncode); print(log[-3000:]); break
    name, target = m.group(1), int(m.group(3), 16)
    cur = next(f for f in funcs if f[0] == name)
    owner = max((f for f in funcs if f[1] <= target), key=lambda f: f[1])
    new_end = max(owner[1] + owner[2], target + 4)
    if target < cur[1]:
        print('backward branch', name, hex(target)); break
    new_size = new_end - cur[1]
    print('extend %s 0x%X -> 0x%X (target in %s)' % (name, cur[2], new_size, owner[0]))
    txt = txt.replace('{ name = "%s", vram = 0x%08X, size = 0x%X }' % cur,
                      '{ name = "%s", vram = 0x%08X, size = 0x%X }' % (name, cur[1], new_size))
    open(SYMS, 'w').write(txt)
