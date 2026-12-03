#!/usr/bin/env python3
"""Converts SingleStepTests 8088 v2 JSON into a compact binary file for sst.c.
usage: convert.py <sst v2 dir> <out file> [tests per opcode]"""
import gzip, json, os, struct, sys

REGS = ['ax', 'bx', 'cx', 'dx', 'cs', 'ss', 'ds', 'es', 'sp', 'bp', 'si', 'di', 'ip', 'flags']
src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
meta = json.load(open(os.path.join(src, 'metadata.json')))['opcodes']
out = open(dst, 'wb')
total = 0
for name in sorted(os.listdir(src)):
    if not name.endswith('.json.gz'):
        continue
    parts = name[:-8].split('.')
    m = meta[parts[0]]
    if len(parts) > 1:
        m = m['reg'][parts[1]]
    status = m.get('status')
    if status not in ('normal', 'alias', 'undocumented', 'fpu'):
        continue
    mask = m.get('flags-mask', 0xFFFF)
    tests = json.load(gzip.open(os.path.join(src, name)))[:limit]
    for t in tests:
        ini, fin = t['initial'], t['final']
        regs0 = [ini['regs'][r] for r in REGS]
        regs1 = [fin['regs'].get(r, ini['regs'][r]) for r in REGS]
        name_b = t['name'].encode()[:60]
        out.write(struct.pack('<H', mask))
        out.write(struct.pack('<B', len(name_b)) + name_b)
        out.write(struct.pack('<14H', *regs0))
        out.write(struct.pack('<I', len(ini['ram'])))
        for a, v in ini['ram']:
            out.write(struct.pack('<IB', a, v))
        out.write(struct.pack('<14H', *regs1))
        out.write(struct.pack('<I', len(fin['ram'])))
        for a, v in fin['ram']:
            out.write(struct.pack('<IB', a, v))
        total += 1
print(total, 'tests')
