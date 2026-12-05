#!/usr/bin/env python3
"""Converts the SM83 SingleStepTests JSON (v1) into a binary for sst.c.
usage: convert.py <sm83/v1> <out> [tests per opcode]"""
import json, os, struct, sys

src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
out = open(dst, 'wb')
n = 0
for code in range(512):
    name = ('%02x.json' % code) if code < 256 else ('cb %02x.json' % (code - 256))
    path = os.path.join(src, name)
    if not os.path.exists(path):
        continue
    tests = json.load(open(path))
    for t in tests[:limit]:
        i, f = t['initial'], t['final']
        out.write(struct.pack('<HB', code, len(t['cycles'])))
        for s in (i, f):
            out.write(struct.pack('<HHBBBBBBBBBB', s['pc'], s['sp'], s['a'], s['f'], s['b'], s['c'], s['d'], s['e'],
                                  s['h'], s['l'], s.get('ime', 0), s.get('ie', 0)))
            out.write(struct.pack('<H', len(s['ram'])))
            for a, v in s['ram']:
                out.write(struct.pack('<HB', a, v))
        n += 1
print(n, 'tests')
