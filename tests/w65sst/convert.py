#!/usr/bin/env python3
"""Converts the 65816 SingleStepTests JSON (v1) into a binary for sst.c.
usage: convert.py <65816 repo checkout> <out> [tests per file]
Reads the files straight from git, so the repo needn't be checked out."""
import json, struct, subprocess, sys

src, dst = sys.argv[1], sys.argv[2]
limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
out = open(dst, 'wb')
n = 0
for code in range(256):
    for mode in 'ne':
        name = 'v1/%02x.%s.json' % (code, mode)
        data = subprocess.run(['git', '-C', src, 'show', 'HEAD:' + name], capture_output=True).stdout
        if not data:
            continue
        for t in json.loads(data)[:limit]:
            out.write(struct.pack('<H', len(t['cycles'])))
            for s in (t['initial'], t['final']):
                out.write(struct.pack('<HHBHHHBHBBH', s['pc'], s['s'], s['p'], s['a'], s['x'], s['y'], s['dbr'], s['d'],
                                      s['pbr'], s['e'], len(s['ram'])))
                for a, v in s['ram']:
                    out.write(struct.pack('<IB', a, v))
            n += 1
print(n, 'tests')
