#!/usr/bin/env python3
"""Converts SingleStepTests 680x0 (68000/v1) JSON into a binary file for sst.c.
usage: convert.py <suite>/68000/v1 <out> [tests per file]"""
import gzip, json, os, struct, sys

REGS = ['d0', 'd1', 'd2', 'd3', 'd4', 'd5', 'd6', 'd7', 'a0', 'a1', 'a2', 'a3', 'a4', 'a5', 'a6', 'usp', 'ssp', 'sr', 'pc']
src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
out = open(dst, 'wb')
total = 0
for name in sorted(os.listdir(src)):
    if not name.endswith('.json.gz'):
        continue
    for t in json.load(gzip.open(os.path.join(src, name)))[:limit]:
        ini, fin = t['initial'], t['final']
        nm = t['name'].encode()[:60]
        out.write(struct.pack('<B', len(nm)) + nm)
        out.write(struct.pack('<19I', *[ini[r] for r in REGS]))
        out.write(struct.pack('<2H', *ini['prefetch']))
        out.write(struct.pack('<I', len(ini['ram'])))
        for a, v in ini['ram']:
            out.write(struct.pack('<IB', a, v))
        out.write(struct.pack('<19I', *[fin[r] for r in REGS]))
        out.write(struct.pack('<I', len(fin['ram'])))
        for a, v in fin['ram']:
            out.write(struct.pack('<IB', a, v))
        total += 1
print(total, 'tests')
