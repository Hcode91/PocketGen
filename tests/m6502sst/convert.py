#!/usr/bin/env python3
"""Converts SingleStepTests 6502 JSON files (one per opcode, from
github.com/SingleStepTests/65x02, directory 6502/v1) into tests.txt for sst.c.
Usage: convert.py <dir with *.json> [tests per opcode]"""
import glob, json, os, sys
d = sys.argv[1]
per = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
with open('tests.txt', 'w') as out:
    for f in sorted(glob.glob(os.path.join(d, '*.json'))):
        for t in json.load(open(f))[:per]:
            st = lambda s: '%d %d %d %d %d %d' % (s['pc'], s['s'], s['a'], s['x'], s['y'], s['p'])
            out.write('T %s %s %d\n' % (st(t['initial']), st(t['final']), len(t['cycles'])))
            out.write('I %s\n' % ' '.join('%d %d' % (a, v) for a, v in t['initial']['ram']))
            out.write('F %s\n' % ' '.join('%d %d' % (a, v) for a, v in t['final']['ram']))
