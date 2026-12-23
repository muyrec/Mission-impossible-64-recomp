#!/usr/bin/env python3
"""Build mi64.us.syms.toml for N64Recomp from the splat disassembly + libultra matches."""
import re, sys
ASM = sys.argv[1]           # splat asm/1000.s
LIBS = sys.argv[2:-1]       # n64sym name lists (addr name)
OUT = sys.argv[-1]
TEXT_END = 0x80083E60       # CPU code ends here; RSP microcode follows

names = {}
for p in LIBS:
    for l in open(p):
        a, n = l.split()[:2]
        a = int(a, 16)
        if re.search(r'_(text|data|rodata|bss)_[0-9A-F]+$', n):
            continue
        if a < 0x80072BF0:   # game code: short signature hits here are false positives
            continue
        names.setdefault(a, n)
# hand-identified by instruction pattern (cache ops)
names.update({0x80076950: 'osInvalDCache', 0x80076B40: 'osWritebackDCache',
              0x80076BC0: 'osWritebackDCacheAll', 0x80081480: 'osInvalICache',
              0x8007E0E0: 'osViGetNextFramebuffer'})

funcs = []
for m in re.finditer(r'^nonmatching (func_([0-9A-F]{8})), (0x[0-9A-F]+)', open(ASM).read(), re.M):
    vram = int(m.group(2), 16); size = int(m.group(3), 16)
    if vram >= TEXT_END: continue
    funcs.append((vram, size))
funcs.sort()
# clip sizes so functions never overlap and never cross TEXT_END
out = []
used = set()
for i, (v, s) in enumerate(funcs):
    nxt = funcs[i+1][0] if i+1 < len(funcs) else TEXT_END
    s = min(s, nxt - v)
    n = names.get(v, 'func_%08X' % v)
    if n in used: n = '%s_%08X' % (n, v)
    used.add(n)
    out.append((v, s, n))

with open(OUT, 'w') as f:
    f.write('[[section]]\nname = ".main"\nrom = 0x1000\nvram = 0x80000400\nsize = 0x%X\n\nfunctions = [\n' % (TEXT_END - 0x80000400))
    for v, s, n in out:
        f.write('    { name = "%s", vram = 0x%08X, size = 0x%X },\n' % (n, v, s))
    f.write(']\n')
print(len(out), 'functions,', sum(1 for v,s,n in out if not n.startswith('func_')), 'named')
