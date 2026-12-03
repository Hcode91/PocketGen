#!/usr/bin/env python3
"""Converts SingleStepTests rockwell65c02 JSON into a binary for sst.c, keeping
only opcodes the HuC6280 shares with the 65C02.
usage: convert.py <rockwell65c02/v1> <out> [tests per opcode]"""
import json, os, struct, sys

# new or different on the HuC6280
SKIP = {0x02, 0x22, 0x42, 0x62, 0x82, 0xC2, 0xE2, 0x44, 0x54, 0xD4, 0xF4, 0x5C, 0xDC, 0xFC, 0x89, 0x00, 0xCB, 0xDB}
SKIP |= {c for c in range(256) if c & 0x0F == 0x03 or c & 0x0F == 0x0B}
# 65C02 TSB/TRB leave N and V alone and PHP pushes bit 5 set; the HuC6280 differs
SKIP |= {0x04, 0x0C, 0x14, 0x1C, 0x08}
# opcodes that only touch the zero page, the stack or nothing: low memory is fine for them
ZP_ONLY = {c for c in range(256) if (c & 0x0F) in (0x04, 0x05, 0x06, 0x07, 0x08, 0x0A, 0x0F) and c not in (0x0C,)}
ZP_ONLY |= {c for c in range(256) if (c & 0x1F) in (0x14, 0x15, 0x16)}
ZP_ONLY |= {0x18, 0x38, 0x58, 0x78, 0x98, 0xB8, 0xD8, 0xF8, 0x1A, 0x3A, 0x5A, 0x7A, 0x9A, 0xBA, 0xDA, 0xFA,
            0x20, 0x40, 0x60, 0xA0, 0xA2, 0xA9, 0xC0, 0xE0, 0x09, 0x29, 0x49, 0x69, 0xC9, 0xE9}
ZP_ONLY |= {c for c in range(256) if (c & 0x1F) == 0x10} | {0x80}
ALU_D = {c for c in range(256) if (c & 0xE0) in (0x60, 0xE0) and (c & 0x1F) in (0x01, 0x05, 0x09, 0x0D, 0x11, 0x12, 0x15, 0x19, 0x1D)}
src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
out = open(dst, 'wb')
n = 0
for code in range(256):
    if code in SKIP:
        continue
    tests = json.load(open(os.path.join(src, '%02x.json' % code)))
    k = 0
    for t in tests:
        if k >= limit:
            break
        i, f = t['initial'], t['final']
        if code in ALU_D and i['p'] & 0x08:
            continue
        addrs = [a for a, v in i['ram']] + [a for a, v in f['ram']]
        if code not in ZP_ONLY and any(a < 0x200 for a in addrs):
            continue
        if i['pc'] < 0x208 or i['pc'] > 0xFFF0 or any(0x2000 <= a < 0x2200 for a in addrs):
            continue
        out.write(struct.pack('<B', code))
        for s in (i, f):
            out.write(struct.pack('<HBBBBB', s['pc'], s['s'], s['a'], s['x'], s['y'], s['p']))
            out.write(struct.pack('<H', len(s['ram'])))
            for a, v in s['ram']:
                out.write(struct.pack('<HB', a, v))
        k += 1
        n += 1
print(n, 'tests')
