#!/usr/bin/env python3
"""Find busy-wait loops (backward branch over a body of loads only) in the splat asm.
Under the recompiled runtime only one game thread runs at a time, so these must yield."""
import re, sys
lines = open(sys.argv[1]).read().splitlines()
func = None; labels = {}; body = []
ins_re = re.compile(r'/\* [0-9A-F]+ ([0-9A-F]{8}) [0-9A-F]{8} \*/\s+(\S+)\s*(.*)')
out = []
cur = []   # (vram, mnemonic, args)
for l in lines:
    m = re.match(r'glabel (\S+)', l)
    if m: func = m.group(1); cur = []; labels = {func: 0}; continue
    m = re.match(r'\s+\.(L[0-9A-F]{8}):', l)
    if m: labels[m.group(1)] = len(cur); continue
    m = ins_re.search(l)
    if not m or func is None: continue
    vram, mn, args = int(m.group(1), 16), m.group(2), m.group(3)
    cur.append((vram, mn, args))
    if mn in ('beq', 'bne', 'beqz', 'bnez', 'bgez', 'bltz', 'blez', 'bgtz', 'beql', 'bnel'):
        t = re.search(r'\.(L[0-9A-F]{8})|(func_[0-9A-F]{8})$', args)
        key = t and (t.group(1) or t.group(2))
        if key and key in labels:
            start = labels[key]
            seg = cur[start:-1]
            if 0 < len(seg) <= 8 and all(s[1] in ('lui','lw','lh','lhu','lb','lbu','andi','nop','addiu','sll','srl','and','or','sltu','slt','sltiu','slti','addu','subu','xor','srl','sra') for s in seg) \
               and any(s[1] in ('lw','lh','lhu','lb','lbu') for s in seg):
                out.append((func, seg[0][0], vram))
for f, loop_start, br in out:
    print('%s 0x%08X 0x%08X' % (f, loop_start, br))
