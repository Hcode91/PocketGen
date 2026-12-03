#!/usr/bin/env python3
"""Generates the HuC6280 interpreter (h6280/h6280.c) and the recompiler's
opcode table (recomp/h6280_ops.inc) from one set of instruction bodies.

Tokens in bodies (filled by the interpreter at run time, baked in by the
recompiler):
  @B1 @B2      operand bytes 1 and 2
  @W1 @W2 @W3 @W5   little-endian words starting at operand byte 1, 2, 3, 5
  @PC          address of the opcode    @NEXT  address after the instruction
Flows: seq, jump, cjump, call, dyn (back to the dispatcher), store (seq, but
may unmask an interrupt). Targets: none, abs (@W1), rel (@B1), rel2 (@B2).
Cycle counts follow MAME's h6280.cpp (BSD-3-Clause).
"""
import sys

OPS = {}


def op(code, name, length, cyc, body, flow='seq', target='none', tclear=True):
    assert code not in OPS, hex(code)
    if tclear:
        body = 'z->p &= (uint8_t)~HF_T; ' + body
    OPS[code] = dict(name=name, len=length, cyc=cyc, body=body, flow=flow, target=target)


# addressing modes: (length, address expression or None, read expression, write fn)
MODES = {
    'imm': (2, None, '(uint8_t)@B1', None),
    'zp': (2, '@B1', 'hrdz(z, @B1)', 'hwrz(z, @B1, {v})'),
    'zpx': (2, '(uint8_t)(@B1 + z->x)', 'hrdz(z, (uint8_t)(@B1 + z->x))', 'hwrz(z, (uint8_t)(@B1 + z->x), {v})'),
    'zpy': (2, '(uint8_t)(@B1 + z->y)', 'hrdz(z, (uint8_t)(@B1 + z->y))', 'hwrz(z, (uint8_t)(@B1 + z->y), {v})'),
    'abs': (3, '@W1', 'hrd(z, @W1)', 'hwr(z, @W1, {v})'),
    'abx': (3, '(uint16_t)(@W1 + z->x)', 'hrd(z, (uint16_t)(@W1 + z->x))', 'hwr(z, (uint16_t)(@W1 + z->x), {v})'),
    'aby': (3, '(uint16_t)(@W1 + z->y)', 'hrd(z, (uint16_t)(@W1 + z->y))', 'hwr(z, (uint16_t)(@W1 + z->y), {v})'),
    'zpi': (2, 'hrdz16(z, @B1)', None, None),
    'idx': (2, 'hrdz16(z, (uint8_t)(@B1 + z->x))', None, None),
    'idy': (2, '(uint16_t)(hrdz16(z, @B1) + z->y)', None, None),
}


def rd(mode):
    n, addr, r, w = MODES[mode]
    return r if r else 'hrd(z, %s)' % addr


def rmw_body(mode, fn):
    n, addr, r, w = MODES[mode]
    if mode.startswith('zp'):
        return '{ uint8_t ea = %s; hwrz(z, ea, %s(z, hrdz(z, ea))); }' % (addr, fn)
    return '{ uint16_t ea = %s; hwr(z, ea, %s(z, hrd(z, ea))); }' % (addr, fn)


def store_body(mode, val):
    n, addr, r, w = MODES[mode]
    if w:
        return w.format(v=val) + ';'
    return 'hwr(z, %s, %s);' % (addr, val)


def build():
    # ALU group: ORA AND EOR ADC STA LDA CMP SBC, column 1 / 5 / 9 / D / 2
    alu = ['ora', 'and', 'eor', 'adc', 'sta', 'lda', 'cmp', 'sbc']
    layouts = [(0x01, 'idx', 7), (0x11, 'idy', 7), (0x12, 'zpi', 7), (0x05, 'zp', 4), (0x15, 'zpx', 4),
               (0x09, 'imm', 2), (0x19, 'aby', 5), (0x0D, 'abs', 5), (0x1D, 'abx', 5)]
    for i, name in enumerate(alu):
        for base, mode, cyc in layouts:
            code = base + i * 0x20
            if name == 'sta' and mode == 'imm':
                continue
            n = MODES[mode][0]
            if name == 'sta':
                op(code, 'sta ' + mode, n, cyc, store_body(mode, 'z->a'), flow='store')
            elif name == 'lda':
                op(code, 'lda ' + mode, n, cyc, 'z->a = hnz(z, %s);' % rd(mode))
            elif name == 'cmp':
                op(code, 'cmp ' + mode, n, cyc, 'h_cmp(z, z->a, %s);' % rd(mode))
            else:
                # T-flag aware: the helper clears T itself
                flow = 'store'  # in T mode these write zero page
                op(code, name + ' ' + mode, n, cyc, 'h_%s(z, %s);' % (name, rd(mode)), flow=flow, tclear=False)
    op(0x89, 'bit imm', 2, 2, 'h_bit(z, (uint8_t)@B1, z->a);')
    for code, mode, cyc in ((0x24, 'zp', 4), (0x34, 'zpx', 4), (0x2C, 'abs', 5), (0x3C, 'abx', 5)):
        op(code, 'bit', MODES[mode][0], cyc, 'h_bit(z, %s, z->a);' % rd(mode))
    # shifts, INC/DEC
    for name, col in (('asl', 0x00), ('rol', 0x20), ('lsr', 0x40), ('ror', 0x60), ('dec', 0xC0), ('inc', 0xE0)):
        fn = {'asl': 'h_asl', 'rol': 'h_rol', 'lsr': 'h_lsr', 'ror': 'h_ror'}.get(name)
        for off, mode, cyc in ((0x06, 'zp', 6), (0x16, 'zpx', 6), (0x0E, 'abs', 7), (0x1E, 'abx', 7)):
            if fn:
                body = rmw_body(mode, fn)
            else:
                d = '+ 1' if name == 'inc' else '- 1'
                n, addr, r, w = MODES[mode]
                if mode.startswith('zp'):
                    body = '{ uint8_t ea = %s; hwrz(z, ea, hnz(z, (uint8_t)(hrdz(z, ea) %s))); }' % (addr, d)
                else:
                    body = '{ uint16_t ea = %s; hwr(z, ea, hnz(z, (uint8_t)(hrd(z, ea) %s))); }' % (addr, d)
            op(col + off, name + ' ' + mode, MODES[mode][0], cyc, body, flow='store')
        if fn:
            op(col + 0x0A, name + ' a', 1, 2, 'z->a = %s(z, z->a);' % fn)
    op(0x1A, 'inc a', 1, 2, 'z->a = hnz(z, (uint8_t)(z->a + 1));')
    op(0x3A, 'dec a', 1, 2, 'z->a = hnz(z, (uint8_t)(z->a - 1));')
    # loads / stores of X and Y
    for code, mode, cyc in ((0xA2, 'imm', 2), (0xA6, 'zp', 4), (0xB6, 'zpy', 4), (0xAE, 'abs', 5), (0xBE, 'aby', 5)):
        op(code, 'ldx', MODES[mode][0], cyc, 'z->x = hnz(z, %s);' % rd(mode))
    for code, mode, cyc in ((0xA0, 'imm', 2), (0xA4, 'zp', 4), (0xB4, 'zpx', 4), (0xAC, 'abs', 5), (0xBC, 'abx', 5)):
        op(code, 'ldy', MODES[mode][0], cyc, 'z->y = hnz(z, %s);' % rd(mode))
    for code, mode, cyc in ((0x86, 'zp', 4), (0x96, 'zpy', 4), (0x8E, 'abs', 5)):
        op(code, 'stx', MODES[mode][0], cyc, store_body(mode, 'z->x'), flow='store')
    for code, mode, cyc in ((0x84, 'zp', 4), (0x94, 'zpx', 4), (0x8C, 'abs', 5)):
        op(code, 'sty', MODES[mode][0], cyc, store_body(mode, 'z->y'), flow='store')
    for code, mode, cyc in ((0x64, 'zp', 4), (0x74, 'zpx', 4), (0x9C, 'abs', 5), (0x9E, 'abx', 5)):
        op(code, 'stz', MODES[mode][0], cyc, store_body(mode, '0'), flow='store')
    for code, mode, cyc in ((0xE0, 'imm', 2), (0xE4, 'zp', 4), (0xEC, 'abs', 5)):
        op(code, 'cpx', MODES[mode][0], cyc, 'h_cmp(z, z->x, %s);' % rd(mode))
    for code, mode, cyc in ((0xC0, 'imm', 2), (0xC4, 'zp', 4), (0xCC, 'abs', 5)):
        op(code, 'cpy', MODES[mode][0], cyc, 'h_cmp(z, z->y, %s);' % rd(mode))
    # TSB TRB
    for code, fn, mode, cyc in ((0x04, 'h_tsb', 'zp', 6), (0x0C, 'h_tsb', 'abs', 7), (0x14, 'h_trb', 'zp', 6), (0x1C, 'h_trb', 'abs', 7)):
        op(code, fn, MODES[mode][0], cyc, rmw_body(mode, fn), flow='store')
    # TST #imm, ea: operand bytes: imm, then address
    op(0x83, 'tst zp', 3, 7, 'h_bit(z, hrdz(z, @B2), (uint8_t)@B1);')
    op(0xA3, 'tst zpx', 3, 7, 'h_bit(z, hrdz(z, (uint8_t)(@B2 + z->x)), (uint8_t)@B1);')
    op(0x93, 'tst abs', 4, 8, 'h_bit(z, hrd(z, @W2), (uint8_t)@B1);')
    op(0xB3, 'tst abx', 4, 8, 'h_bit(z, hrd(z, (uint16_t)(@W2 + z->x)), (uint8_t)@B1);')
    # RMB / SMB / BBR / BBS
    for b in range(8):
        op(0x07 + b * 0x10, 'rmb', 2, 7, 'hwrz(z, @B1, (uint8_t)(hrdz(z, @B1) & ~%d));' % (1 << b), flow='store')
        op(0x87 + b * 0x10, 'smb', 2, 7, 'hwrz(z, @B1, (uint8_t)(hrdz(z, @B1) | %d));' % (1 << b), flow='store')
        op(0x0F + b * 0x10, 'bbr', 3, 6,
           'if (!(hrdz(z, @B1) & %d)) { z->pc = (uint16_t)(@NEXT + (int8_t)@B2); HCYC(z, 2); }' % (1 << b),
           flow='cjump', target='rel2')
        op(0x8F + b * 0x10, 'bbs', 3, 6,
           'if (hrdz(z, @B1) & %d) { z->pc = (uint16_t)(@NEXT + (int8_t)@B2); HCYC(z, 2); }' % (1 << b),
           flow='cjump', target='rel2')
    # branches
    conds = {0x10: '!(z->p & HF_N)', 0x30: '(z->p & HF_N)', 0x50: '!(z->p & HF_V)', 0x70: '(z->p & HF_V)',
             0x90: '!(z->p & HF_C)', 0xB0: '(z->p & HF_C)', 0xD0: '!(z->p & HF_Z)', 0xF0: '(z->p & HF_Z)'}
    for code, c in conds.items():
        op(code, 'bcc', 2, 2, 'if (%s) { z->pc = (uint16_t)(@NEXT + (int8_t)@B1); HCYC(z, 2); }' % c, flow='cjump', target='rel')
    op(0x80, 'bra', 2, 4, 'z->pc = (uint16_t)(@NEXT + (int8_t)@B1);', flow='jump', target='rel')
    op(0x44, 'bsr', 2, 8, 'hpush(z, (uint8_t)((@NEXT - 1) >> 8)); hpush(z, (uint8_t)(@NEXT - 1)); z->pc = (uint16_t)(@NEXT + (int8_t)@B1);',
       flow='call', target='rel')
    # jumps
    op(0x4C, 'jmp', 3, 4, 'z->pc = @W1;', flow='jump', target='abs')
    op(0x6C, 'jmp ind', 3, 7, 'z->pc = hrd16(z, @W1);', flow='dyn')
    op(0x7C, 'jmp iax', 3, 7, 'z->pc = hrd16(z, (uint16_t)(@W1 + z->x));', flow='dyn')
    op(0x20, 'jsr', 3, 7, 'hpush(z, (uint8_t)((@NEXT - 1) >> 8)); hpush(z, (uint8_t)(@NEXT - 1)); z->pc = @W1;',
       flow='call', target='abs')
    op(0x60, 'rts', 1, 7, '{ uint16_t lo = hpull(z); z->pc = (uint16_t)((lo | hpull(z) << 8) + 1); }', flow='dyn')
    op(0x40, 'rti', 1, 7, 'z->p = (uint8_t)(hpull(z) | HF_B); { uint16_t lo = hpull(z); z->pc = (uint16_t)(lo | hpull(z) << 8); }',
       flow='dyn', tclear=False)
    op(0x00, 'brk', 2, 8, 'hpush(z, (uint8_t)(@NEXT >> 8)); hpush(z, (uint8_t)@NEXT); hpush(z, z->p); '
       'z->p = (uint8_t)((z->p & ~HF_D) | HF_I); z->pc = hrd16(z, 0xFFF6);', flow='dyn')
    # stack
    op(0x08, 'php', 1, 3, 'hpush(z, z->p);', flow='store')
    op(0x28, 'plp', 1, 4, 'z->p = (uint8_t)(hpull(z) | HF_B);', flow='dyn', tclear=False)
    op(0x48, 'pha', 1, 3, 'hpush(z, z->a);', flow='store')
    op(0x68, 'pla', 1, 4, 'z->a = hnz(z, hpull(z));')
    op(0xDA, 'phx', 1, 3, 'hpush(z, z->x);', flow='store')
    op(0xFA, 'plx', 1, 4, 'z->x = hnz(z, hpull(z));')
    op(0x5A, 'phy', 1, 3, 'hpush(z, z->y);', flow='store')
    op(0x7A, 'ply', 1, 4, 'z->y = hnz(z, hpull(z));')
    # flags and transfers
    simple = {
        0x18: ('clc', 'z->p &= (uint8_t)~HF_C;'), 0x38: ('sec', 'z->p |= HF_C;'),
        0xD8: ('cld', 'z->p &= (uint8_t)~HF_D;'), 0xF8: ('sed', 'z->p |= HF_D;'),
        0x78: ('sei', 'z->p |= HF_I;'), 0xB8: ('clv', 'z->p &= (uint8_t)~HF_V;'),
        0xAA: ('tax', 'z->x = hnz(z, z->a);'), 0xA8: ('tay', 'z->y = hnz(z, z->a);'),
        0x8A: ('txa', 'z->a = hnz(z, z->x);'), 0x98: ('tya', 'z->a = hnz(z, z->y);'),
        0xBA: ('tsx', 'z->x = hnz(z, z->s);'), 0x9A: ('txs', 'z->s = z->x;'),
        0xCA: ('dex', 'z->x = hnz(z, (uint8_t)(z->x - 1));'), 0x88: ('dey', 'z->y = hnz(z, (uint8_t)(z->y - 1));'),
        0xE8: ('inx', 'z->x = hnz(z, (uint8_t)(z->x + 1));'), 0xC8: ('iny', 'z->y = hnz(z, (uint8_t)(z->y + 1));'),
        0x62: ('cla', 'z->a = 0;'), 0x82: ('clx', 'z->x = 0;'), 0xC2: ('cly', 'z->y = 0;'),
        0xEA: ('nop', '(void)0;'),
    }
    for code, (name, body) in simple.items():
        op(code, name, 1, 2, body)
    op(0x58, 'cli', 1, 2, 'z->p &= (uint8_t)~HF_I;', flow='dyn')
    op(0x02, 'sxy', 1, 3, '{ uint8_t t = z->x; z->x = z->y; z->y = t; }')
    op(0x22, 'sax', 1, 3, '{ uint8_t t = z->x; z->x = z->a; z->a = t; }')
    op(0x42, 'say', 1, 3, '{ uint8_t t = z->y; z->y = z->a; z->a = t; }')
    op(0xF4, 'set', 1, 2, 'z->p |= HF_T;', tclear=False)
    op(0x54, 'csl', 1, 3, 'z->speed = 4;')
    op(0xD4, 'csh', 1, 3, 'z->speed = 1;')
    # memory mapping registers
    op(0x53, 'tam', 2, 5, '{ for (int i = 0; i < 8; i++) if (@B1 & (1 << i)) z->mpr[i] = z->a; }', flow='dyn')
    op(0x43, 'tma', 2, 4, '{ for (int i = 0; i < 8; i++) if (@B1 & (1 << i)) z->a = z->mpr[i]; }')
    # VDC shortcuts: physical $1FE000/2/3
    op(0x03, 'st0', 2, 5, 'z->write(z->userdata, 0x1FE000, (uint8_t)@B1);', flow='store')
    op(0x13, 'st1', 2, 5, 'z->write(z->userdata, 0x1FE002, (uint8_t)@B1);', flow='store')
    op(0x23, 'st2', 2, 5, 'z->write(z->userdata, 0x1FE003, (uint8_t)@B1);', flow='store')
    # block transfers: source, destination, length
    for code, kind in ((0x73, 0), (0xC3, 1), (0xD3, 2), (0xE3, 3), (0xF3, 4)):
        op(code, 'block', 7, 0, 'h_block(z, %d, @W1, @W3, @W5);' % kind, flow='store')
    # everything else is a 2-cycle NOP (63 is 4)
    for code in range(256):
        if code not in OPS:
            op(code, 'nop', 1, 4 if code == 0x63 else 2, '(void)0;')


def interp_body(b):
    out = b.replace('@PC', 'pc0').replace('@NEXT', 'next')
    for t, e in (('@W1', 'W(1)'), ('@W2', 'W(2)'), ('@W3', 'W(3)'), ('@W5', 'W(5)'), ('@B1', 'o[1]'), ('@B2', 'o[2]')):
        out = out.replace(t, e)
    assert '@' not in out, out
    return out


FLOWS = {'seq': 0, 'jump': 1, 'cjump': 2, 'call': 3, 'dyn': 4, 'store': 5}
TARGETS = {'none': 0, 'abs': 1, 'rel': 2, 'rel2': 3}


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def write(root):
    w = ['// Generated by tools/gen_h6280.py. Do not edit.', '#include "h6280.h"', '',
         '#define W(i) ((uint16_t)(o[i] | o[(i) + 1] << 8))', '',
         'void h6280_exec(h6280 *z) {',
         '    uint16_t pc0 = z->pc;',
         '    uint8_t o[7];',
         '    o[0] = hrd(z, pc0);',
         '    static const unsigned char len[256] = {%s};' % ','.join(str(OPS[c]['len']) for c in range(256)),
         '    for (int i = 1; i < len[o[0]]; i++) o[i] = hrd(z, (uint16_t)(pc0 + i));',
         '    uint16_t next = (uint16_t)(pc0 + len[o[0]]);',
         '    z->pc = next;',
         '    (void)next;',
         '    switch (o[0]) {']
    for c in range(256):
        h = OPS[c]
        w.append('    case 0x%02X: HCYC(z, %d); { %s } break;  // %s' % (c, h['cyc'], interp_body(h['body']), h['name']))
    w.append('    }')
    w.append('}')
    open(root + '/h6280/h6280.c', 'w').write('\n'.join(w) + '\n')

    t = ['// Generated by tools/gen_h6280.py. Do not edit.',
         '// HuC6280 opcodes for the recompiler: body, length, flow, target kind, cycles.',
         'typedef struct { const char *body; unsigned char len, flow, target, cyc; } pg_h6280_op;',
         'static const pg_h6280_op pg_h6280_ops[256] = {']
    for c in range(256):
        h = OPS[c]
        t.append('    {%s, %d, %d, %d, %d},  // %02X %s' % (c_str(h['body']), h['len'], FLOWS[h['flow']], TARGETS[h['target']], h['cyc'], c, h['name']))
    t.append('};')
    open(root + '/recomp/h6280_ops.inc', 'w').write('\n'.join(t) + '\n')
    print(len(OPS), 'opcodes')


if __name__ == '__main__':
    build()
    write(sys.argv[1] if len(sys.argv) > 1 else '.')
