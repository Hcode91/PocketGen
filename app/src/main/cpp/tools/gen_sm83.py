#!/usr/bin/env python3
"""Generates the SM83 (Game Boy) interpreter (sm83/sm83.c) and the
recompiler's opcode table (recomp/sm83_ops.inc) from one set of instruction
bodies. Entries 0-255 are the main opcodes, 256-511 the CB-prefixed ones.

Tokens in bodies (filled by the interpreter at run time, baked in by the
recompiler):
  @B1   operand byte          @W1   little-endian operand word
  @PC   address of the opcode @NEXT address after the instruction
Flows: seq, jump, cjump, call, dyn (back to the dispatcher), store (seq, but
may change IE/IF or the ROM bank). Targets: none, abs (@W1), rel (@B1).
Cycles are T-states for the untaken case; bodies add the rest when taken.
"""
import sys

OPS = {}


def op(code, name, length, cyc, body, flow='seq', target='none'):
    assert code not in OPS, hex(code)
    OPS[code] = dict(name=name, len=length, cyc=cyc, body=body, flow=flow, target=target)


R = ['z->b', 'z->c', 'z->d', 'z->e', 'z->h', 'z->l', None, 'z->a']
RN = ['b', 'c', 'd', 'e', 'h', 'l', '(hl)', 'a']


def rd_r(i):
    return 'grd(z, GHL(z))' if i == 6 else R[i]


def wr_r(i, v):
    return 'gwr(z, GHL(z), %s);' % v if i == 6 else '%s = %s;' % (R[i], v)


PAIRS = ['bc', 'de', 'hl', 'sp']


def get_rr(i):
    return ['GBC(z)', 'GDE(z)', 'GHL(z)', 'z->sp'][i]


def set_rr(i, v):
    return ['gset_bc(z, %s);', 'gset_de(z, %s);', 'gset_hl(z, %s);', 'z->sp = %s;'][i] % v


COND = ['!(z->f & GF_Z)', '(z->f & GF_Z)', '!(z->f & GF_C)', '(z->f & GF_C)']
CN = ['nz', 'z', 'nc', 'c']


def build():
    op(0x00, 'nop', 1, 4, '(void)0;')
    op(0x10, 'stop', 2, 4, '(void)0;')
    op(0x76, 'halt', 1, 4, 'z->halted = 1;', flow='dyn')
    op(0xF3, 'di', 1, 4, 'z->ime = 0; z->ei_delay = 0;')
    op(0xFB, 'ei', 1, 4, 'z->ei_delay = 1;', flow='dyn')
    for i in range(4):
        op(0x01 + i * 16, 'ld %s,d16' % PAIRS[i], 3, 12, set_rr(i, '@W1'))
        op(0x03 + i * 16, 'inc ' + PAIRS[i], 1, 8, set_rr(i, '(uint16_t)(%s + 1)' % get_rr(i)))
        op(0x0B + i * 16, 'dec ' + PAIRS[i], 1, 8, set_rr(i, '(uint16_t)(%s - 1)' % get_rr(i)))
        op(0x09 + i * 16, 'add hl,' + PAIRS[i], 1, 8, 'g_add_hl(z, %s);' % get_rr(i))
    op(0x02, 'ld (bc),a', 1, 8, 'gwr(z, GBC(z), z->a);', flow='store')
    op(0x12, 'ld (de),a', 1, 8, 'gwr(z, GDE(z), z->a);', flow='store')
    op(0x22, 'ld (hl+),a', 1, 8, '{ uint16_t a_ = GHL(z); gwr(z, a_, z->a); gset_hl(z, (uint16_t)(a_ + 1)); }', flow='store')
    op(0x32, 'ld (hl-),a', 1, 8, '{ uint16_t a_ = GHL(z); gwr(z, a_, z->a); gset_hl(z, (uint16_t)(a_ - 1)); }', flow='store')
    op(0x0A, 'ld a,(bc)', 1, 8, 'z->a = grd(z, GBC(z));')
    op(0x1A, 'ld a,(de)', 1, 8, 'z->a = grd(z, GDE(z));')
    op(0x2A, 'ld a,(hl+)', 1, 8, '{ uint16_t a_ = GHL(z); z->a = grd(z, a_); gset_hl(z, (uint16_t)(a_ + 1)); }')
    op(0x3A, 'ld a,(hl-)', 1, 8, '{ uint16_t a_ = GHL(z); z->a = grd(z, a_); gset_hl(z, (uint16_t)(a_ - 1)); }')
    for i in range(8):
        hl = i == 6
        if hl:
            op(0x04 + i * 8, 'inc (hl)', 1, 12, '{ uint16_t a_ = GHL(z); gwr(z, a_, g_inc(z, grd(z, a_))); }', flow='store')
            op(0x05 + i * 8, 'dec (hl)', 1, 12, '{ uint16_t a_ = GHL(z); gwr(z, a_, g_dec(z, grd(z, a_))); }', flow='store')
            op(0x06 + i * 8, 'ld (hl),d8', 2, 12, 'gwr(z, GHL(z), (uint8_t)@B1);', flow='store')
        else:
            op(0x04 + i * 8, 'inc ' + RN[i], 1, 4, '%s = g_inc(z, %s);' % (R[i], R[i]))
            op(0x05 + i * 8, 'dec ' + RN[i], 1, 4, '%s = g_dec(z, %s);' % (R[i], R[i]))
            op(0x06 + i * 8, 'ld %s,d8' % RN[i], 2, 8, '%s = (uint8_t)@B1;' % R[i])
    op(0x07, 'rlca', 1, 4, 'z->a = g_rot(z, 0, z->a); z->f &= (uint8_t)~GF_Z;')
    op(0x0F, 'rrca', 1, 4, 'z->a = g_rot(z, 1, z->a); z->f &= (uint8_t)~GF_Z;')
    op(0x17, 'rla', 1, 4, 'z->a = g_rot(z, 2, z->a); z->f &= (uint8_t)~GF_Z;')
    op(0x1F, 'rra', 1, 4, 'z->a = g_rot(z, 3, z->a); z->f &= (uint8_t)~GF_Z;')
    op(0x08, 'ld (a16),sp', 3, 20, 'gwr16(z, @W1, z->sp);', flow='store')
    op(0x18, 'jr', 2, 12, 'z->pc = (uint16_t)(@NEXT + (int8_t)@B1);', flow='jump', target='rel')
    for i in range(4):
        op(0x20 + i * 8, 'jr ' + CN[i], 2, 8,
           'if (%s) { z->pc = (uint16_t)(@NEXT + (int8_t)@B1); GCYC(z, 4); }' % COND[i], flow='cjump', target='rel')
    op(0x27, 'daa', 1, 4, 'g_daa(z);')
    op(0x2F, 'cpl', 1, 4, 'z->a = (uint8_t)~z->a; z->f |= GF_N | GF_H;')
    op(0x37, 'scf', 1, 4, 'z->f = (uint8_t)((z->f & GF_Z) | GF_C);')
    op(0x3F, 'ccf', 1, 4, 'z->f = (uint8_t)((z->f & GF_Z) | ((z->f & GF_C) ^ GF_C));')
    # LD r,r'
    for d in range(8):
        for s in range(8):
            code = 0x40 + d * 8 + s
            if code == 0x76:
                continue
            cyc = 8 if (d == 6 or s == 6) else 4
            op(code, 'ld %s,%s' % (RN[d], RN[s]), 1, cyc, wr_r(d, rd_r(s)), flow='store' if d == 6 else 'seq')
    # ALU
    alu = ['g_add(z, {v}, 0);', 'g_add(z, {v}, 1);', 'g_sub(z, {v}, 0);', 'g_sub(z, {v}, 1);',
           'g_and(z, {v});', 'g_xor(z, {v});', 'g_or(z, {v});', 'g_cp(z, {v});']
    an = ['add', 'adc', 'sub', 'sbc', 'and', 'xor', 'or', 'cp']
    for k in range(8):
        for s in range(8):
            op(0x80 + k * 8 + s, '%s %s' % (an[k], RN[s]), 1, 8 if s == 6 else 4, alu[k].format(v=rd_r(s)))
        op(0xC6 + k * 8, an[k] + ' d8', 2, 8, alu[k].format(v='(uint8_t)@B1'))
    # flow
    for i in range(4):
        op(0xC0 + i * 8, 'ret ' + CN[i], 1, 8, 'if (%s) { z->pc = gpop(z); GCYC(z, 12); }' % COND[i], flow='dyn')
        op(0xC2 + i * 8, 'jp ' + CN[i], 3, 12, 'if (%s) { z->pc = @W1; GCYC(z, 4); }' % COND[i], flow='cjump', target='abs')
        op(0xC4 + i * 8, 'call ' + CN[i], 3, 12, 'if (%s) { gpush(z, @NEXT); z->pc = @W1; GCYC(z, 12); }' % COND[i],
           flow='cjump', target='abs')
    op(0xC9, 'ret', 1, 16, 'z->pc = gpop(z);', flow='dyn')
    op(0xD9, 'reti', 1, 16, 'z->pc = gpop(z); z->ime = 1;', flow='dyn')
    op(0xC3, 'jp', 3, 16, 'z->pc = @W1;', flow='jump', target='abs')
    op(0xE9, 'jp (hl)', 1, 4, 'z->pc = GHL(z);', flow='dyn')
    op(0xCD, 'call', 3, 24, 'gpush(z, @NEXT); z->pc = @W1;', flow='call', target='abs')
    for i in range(8):
        op(0xC7 + i * 8, 'rst %02x' % (i * 8), 1, 16, 'gpush(z, @NEXT); z->pc = 0x%02X;' % (i * 8), flow='dyn')
    for i, (pn, get, sett) in enumerate((('bc', 'GBC(z)', 'gset_bc'), ('de', 'GDE(z)', 'gset_de'),
                                         ('hl', 'GHL(z)', 'gset_hl'), ('af', 'GAF(z)', 'gset_af'))):
        op(0xC1 + i * 16, 'pop ' + pn, 1, 12, '%s(z, gpop(z));' % sett)
        op(0xC5 + i * 16, 'push ' + pn, 1, 16, 'gpush(z, %s);' % get, flow='store')
    # high page and absolute loads
    op(0xE0, 'ldh (a8),a', 2, 12, 'gwr(z, (uint16_t)(0xFF00 | @B1), z->a);', flow='store')
    op(0xF0, 'ldh a,(a8)', 2, 12, 'z->a = grd(z, (uint16_t)(0xFF00 | @B1));')
    op(0xE2, 'ld (c),a', 1, 8, 'gwr(z, (uint16_t)(0xFF00 | z->c), z->a);', flow='store')
    op(0xF2, 'ld a,(c)', 1, 8, 'z->a = grd(z, (uint16_t)(0xFF00 | z->c));')
    op(0xEA, 'ld (a16),a', 3, 16, 'gwr(z, @W1, z->a);', flow='store')
    op(0xFA, 'ld a,(a16)', 3, 16, 'z->a = grd(z, @W1);')
    op(0xE8, 'add sp,r8', 2, 16, 'z->sp = g_sp_plus(z, (uint8_t)@B1);')
    op(0xF8, 'ld hl,sp+r8', 2, 12, 'gset_hl(z, g_sp_plus(z, (uint8_t)@B1));')
    op(0xF9, 'ld sp,hl', 1, 8, 'z->sp = GHL(z);')
    # undefined opcodes lock the CPU up; treat them as a stop in place
    for code in (0xD3, 0xDB, 0xDD, 0xE3, 0xE4, 0xEB, 0xEC, 0xED, 0xF4, 0xFC, 0xFD):
        op(code, 'illegal', 1, 4, 'z->pc = @PC; z->halted = 1; z->ie = 0;', flow='dyn')
    op(0xCB, 'prefix', 1, 4, '(void)0;')  # never run: the decoder uses the CB table
    # CB group
    rn = ['rlc', 'rrc', 'rl', 'rr', 'sla', 'sra', 'swap', 'srl']
    for k in range(8):
        for s in range(8):
            code = 256 + k * 8 + s
            if s == 6:
                op(code, rn[k] + ' (hl)', 2, 16, '{ uint16_t a_ = GHL(z); gwr(z, a_, g_rot(z, %d, grd(z, a_))); }' % k, flow='store')
            else:
                op(code, '%s %s' % (rn[k], RN[s]), 2, 8, '%s = g_rot(z, %d, %s);' % (R[s], k, R[s]))
    for b in range(8):
        for s in range(8):
            op(256 + 0x40 + b * 8 + s, 'bit %d,%s' % (b, RN[s]), 2, 12 if s == 6 else 8, 'g_bit(z, %d, %s);' % (b, rd_r(s)))
            if s == 6:
                op(256 + 0x80 + b * 8 + s, 'res %d,(hl)' % b, 2, 16,
                   '{ uint16_t a_ = GHL(z); gwr(z, a_, (uint8_t)(grd(z, a_) & ~%d)); }' % (1 << b), flow='store')
                op(256 + 0xC0 + b * 8 + s, 'set %d,(hl)' % b, 2, 16,
                   '{ uint16_t a_ = GHL(z); gwr(z, a_, (uint8_t)(grd(z, a_) | %d)); }' % (1 << b), flow='store')
            else:
                op(256 + 0x80 + b * 8 + s, 'res %d,%s' % (b, RN[s]), 2, 8, '%s &= (uint8_t)~%d;' % (R[s], 1 << b))
                op(256 + 0xC0 + b * 8 + s, 'set %d,%s' % (b, RN[s]), 2, 8, '%s |= %d;' % (R[s], 1 << b))
    missing = [hex(c) for c in range(512) if c not in OPS]
    assert not missing, missing


def interp_body(b):
    out = b.replace('@PC', 'pc0').replace('@NEXT', 'next').replace('@W1', 'w1').replace('@B1', 'b1')
    assert '@' not in out, out
    return out


FLOWS = {'seq': 0, 'jump': 1, 'cjump': 2, 'call': 3, 'dyn': 4, 'store': 5}
TARGETS = {'none': 0, 'abs': 1, 'rel': 2}


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def write(root):
    w = ['// Generated by tools/gen_sm83.py. Do not edit.', '#include "sm83.h"', '',
         'void sm83_exec(sm83 *z) {',
         '    uint16_t pc0 = z->pc;',
         '    int code = grd(z, pc0);',
         '    if (code == 0xCB) code = 256 + grd(z, (uint16_t)(pc0 + 1));',
         '    static const unsigned char len[256] = {%s};' % ','.join(str(OPS[c]['len']) for c in range(256)),
         '    int n = code >= 256 ? 2 : len[code];',
         '    uint8_t b1 = n == 2 && code < 256 ? grd(z, (uint16_t)(pc0 + 1)) : 0;',
         '    uint16_t w1 = n == 3 ? (uint16_t)(grd(z, (uint16_t)(pc0 + 1)) | grd(z, (uint16_t)(pc0 + 2)) << 8) : 0;',
         '    uint16_t next = (uint16_t)(pc0 + n);',
         '    z->pc = next;',
         '    (void)b1; (void)w1; (void)next;',
         '    switch (code) {']
    for c in range(512):
        h = OPS[c]
        w.append('    case 0x%03X: GCYC(z, %d); { %s } break;  // %s' % (c, h['cyc'], interp_body(h['body']), h['name']))
    w.append('    }')
    w.append('}')
    open(root + '/sm83/sm83.c', 'w').write('\n'.join(w) + '\n')

    t = ['// Generated by tools/gen_sm83.py. Do not edit.',
         '// SM83 opcodes for the recompiler (256-511: CB prefix): body, length, flow, target kind, cycles.',
         'typedef struct { const char *body; unsigned char len, flow, target, cyc; } pg_sm83_op;',
         'static const pg_sm83_op pg_sm83_ops[512] = {']
    for c in range(512):
        h = OPS[c]
        t.append('    {%s, %d, %d, %d, %d},  // %03X %s' % (c_str(h['body']), h['len'], FLOWS[h['flow']], TARGETS[h['target']], h['cyc'], c, h['name']))
    t.append('};')
    open(root + '/recomp/sm83_ops.inc', 'w').write('\n'.join(t) + '\n')
    print(len(OPS), 'opcodes')


if __name__ == '__main__':
    build()
    write(sys.argv[1] if len(sys.argv) > 1 else '.')
