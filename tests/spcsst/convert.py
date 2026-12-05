#!/usr/bin/env python3
"""Converts the SPC700 SingleStepTests JSON (v1) into a binary for sst.c.
usage: convert.py <spc700 repo checkout> <out> [tests per opcode]
Reads the files straight from git, so the repo needn't be checked out."""
import json, struct, subprocess, sys

src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
out = open(dst, 'wb')
n = 0
for code in range(256):
    data = subprocess.run(['git', '-C', src, 'show', 'HEAD:v1/%02x.json' % code], capture_output=True).stdout
    if not data:
        continue
    for t in json.loads(data)[:limit]:
        out.write(struct.pack('<BH', code, len(t['cycles'])))
        for s in (t['initial'], t['final']):
            out.write(struct.pack('<HBBBBBH', s['pc'], s['a'], s['x'], s['y'], s['sp'], s['psw'], len(s['ram'])))
            for a, v in s['ram']:
                out.write(struct.pack('<HB', a, v))
        n += 1
print(n, 'tests')
