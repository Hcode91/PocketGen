#!/usr/bin/env python3
"""Generates the WDC 65C816 interpreter (w65816/w65.c) and the recompiler's
opcode table (recomp/w65_ops.inc) from one set of instruction bodies.

Every opcode has four forms, one per register width: index mx = (P >> 4) & 3,
bit 0 the X flag (8-bit index registers), bit 1 the M flag (8-bit
accumulator). Emulation mode runs the 8/8 form; the helpers in w65rt.h deal
with its stack and direct page rules. Entry = mx * 256 + opcode.

Tokens in bodies (filled by the interpreter at run time, baked in by the
recompiler):
  @B1 @B2   operand bytes        @W1   operand word       @L1   operand long
  @PC       16-bit address of the opcode      @NEXT  16-bit address after it
Flows: seq, jump, cjump, call, dyn (back to the dispatcher), store (seq, but
may change the interrupt lines), rep/sep (set the widths from @B1), end (like
dyn, but the walk doesn't go on past it).
Targets: none, abs (@W1 in this bank), rel8, rel16, long (@L1), self (@PC).
Cycles: the bodies charge their own bus accesses and internal cycles; the
instruction bytes are charged by whoever fetched them.
"""
import sys

OPS = {}


def op(code, mx, name, length, body, flow='seq', target='none'):
    key = mx * 256 + code
    assert key not in OPS, hex(key)
    OPS[key] = dict(name=name, len=length, body=body, flow=flow, target=target)


def m8(mx):
    return bool(mx & 2)


def x8(mx):
    return bool(mx & 1)


# ---------------------------------------------------------------------------
# Addressing. A mode gives setup code and the address of byte k of the operand.

LIN = 'lin'


def mode_setup(mode, kind, mx):
    """kind: read (index-page penalty), write/rmw (always the extra cycle)."""
    fast = kind == 'read'
    if mode == 'abs':
        return 'uint32_t ea_ = (uint32_t)z->dbr << 16 | @W1;', LIN
    if mode in ('absx', 'absy'):
        r = 'z->x' if mode == 'absx' else 'z->y'
        pen = ('if (!(z->p & W_X) || ((@W1 ^ (uint16_t)(@W1 + %s)) & 0xFF00)) wio(z); ' % r) if fast else 'wio(z); '
        return pen + 'uint32_t ea_ = ((uint32_t)z->dbr << 16) + @W1 + %s;' % r, LIN
    if mode == 'long':
        return 'uint32_t ea_ = @L1;', LIN
    if mode == 'longx':
        return 'uint32_t ea_ = @L1 + z->x;', LIN
    if mode == 'dp':
        return 'wdl(z);', ('dp', '@B1')
    if mode == 'dpx':
        return 'wdl(z); wio(z);', ('dp', '@B1 + z->x')
    if mode == 'dpy':
        return 'wdl(z); wio(z);', ('dp', '@B1 + z->y')
    if mode == 'idp':
        return ('wdl(z); uint16_t p_ = wrd(z, wdpa(z, @B1)); p_ |= (uint16_t)(wrd(z, wdpa(z, @B1 + 1)) << 8); '
                'uint32_t ea_ = ((uint32_t)z->dbr << 16) + p_;'), LIN
    if mode == 'idpx':
        return ('wdl(z); wio(z); uint16_t p_ = wrd(z, wdpa(z, @B1 + z->x)); '
                'p_ |= (uint16_t)(wrd(z, wdpa(z, @B1 + z->x + 1)) << 8); '
                'uint32_t ea_ = ((uint32_t)z->dbr << 16) + p_;'), LIN
    if mode == 'idpy':
        pen = ('if (!(z->p & W_X) || ((p_ ^ (uint16_t)(p_ + z->y)) & 0xFF00)) wio(z); ' if fast else 'wio(z); ')
        return ('wdl(z); uint16_t p_ = wrd(z, wdpa(z, @B1)); p_ |= (uint16_t)(wrd(z, wdpa(z, @B1 + 1)) << 8); ' + pen +
                'uint32_t ea_ = ((uint32_t)z->dbr << 16) + p_ + z->y;'), LIN
    if mode in ('ildp', 'ildpy'):
        s = ('wdl(z); uint32_t ea_ = wrd(z, (uint16_t)(z->d + @B1)); '
             'ea_ |= (uint32_t)wrd(z, (uint16_t)(z->d + @B1 + 1)) << 8; '
             'ea_ |= (uint32_t)wrd(z, (uint16_t)(z->d + @B1 + 2)) << 16;')
        if mode == 'ildpy':
            s += ' ea_ += z->y;'
        return s, LIN
    if mode == 'sr':
        return 'wio(z);', ('bank0', 'z->s + @B1')
    if mode == 'isry':
        return ('wio(z); uint16_t p_ = wrd(z, (uint16_t)(z->s + @B1)); '
                'p_ |= (uint16_t)(wrd(z, (uint16_t)(z->s + @B1 + 1)) << 8); wio(z); '
                'uint32_t ea_ = ((uint32_t)z->dbr << 16) + p_ + z->y;'), LIN
    raise KeyError(mode)


def addr(loc, k):
    if loc == LIN:
        return 'ea_' if k == 0 else 'ea_ + %d' % k
    kind, base = loc
    if kind == 'dp':
        return 'wdpa(z, %s%s)' % (base, '' if k == 0 else ' + %d' % k)
    return '(uint16_t)(%s%s)' % (base, '' if k == 0 else ' + %d' % k)


def read_val(loc, w16):
    if not w16:
        return 'uint8_t v_ = wrd(z, %s);' % addr(loc, 0)
    return 'uint16_t v_ = wrd(z, %s); v_ |= (uint16_t)(wrd(z, %s) << 8);' % (addr(loc, 0), addr(loc, 1))


def write_val(loc, w16, v):
    if not w16:
        return 'wwr(z, %s, (uint8_t)(%s));' % (addr(loc, 0), v)
    return 'wwr(z, %s, (uint8_t)(%s)); wwr(z, %s, (uint8_t)((%s) >> 8));' % (addr(loc, 0), v, addr(loc, 1), v)


# ---------------------------------------------------------------------------
# Operations

def read_op(name, w16):
    s = '16' if w16 else '8'
    if name in ('ora', 'and', 'eor'):
        c = {'ora': '|', 'and': '&', 'eor': '^'}[name]
        if w16:
            return 'z->a = (uint16_t)(z->a %s v_); wnz16(z, z->a);' % c
        return 'z->a = (uint16_t)((z->a & 0xFF00) | (uint8_t)(z->a %s v_)); wnz8(z, (uint8_t)z->a);' % c
    if name == 'adc':
        return 'w_adc%s(z, v_);' % s
    if name == 'sbc':
        return 'w_sbc%s(z, v_);' % s
    if name in ('cmp', 'cpx', 'cpy'):
        r = {'cmp': 'z->a', 'cpx': 'z->x', 'cpy': 'z->y'}[name]
        return 'w_cmp%s(z, (uint%s_t)%s, v_);' % (s, s, r)
    if name == 'lda':
        if w16:
            return 'z->a = v_; wnz16(z, v_);'
        return 'z->a = (uint16_t)((z->a & 0xFF00) | v_); wnz8(z, v_);'
    if name in ('ldx', 'ldy'):
        return 'z->%s = v_; wnz%s(z, v_);' % (name[2], s)
    if name == 'bit':
        return 'w_bit%s(z, v_);' % s
    if name == 'biti':
        return 'w_biti%s(z, v_);' % s
    raise KeyError(name)


def width_of(name, mx):
    if name in ('cpx', 'cpy', 'ldx', 'ldy', 'stx', 'sty'):
        return not x8(mx)
    return not m8(mx)


def gen_read(code, mx, name, mode, length):
    w16 = width_of(name, mx)
    if mode == 'imm':
        n = length + (1 if w16 else 0)
        v = 'uint16_t v_ = @W1;' if w16 else 'uint8_t v_ = (uint8_t)@B1;'
        op(code, mx, '%s #' % name, n, '{ %s %s }' % (v, read_op('biti' if name == 'bit' else name, w16)))
        return
    setup, loc = mode_setup(mode, 'read', mx)
    op(code, mx, '%s %s' % (name, mode), length, '{ %s %s %s }' % (setup, read_val(loc, w16), read_op(name, w16)))


def gen_write(code, mx, name, mode, length):
    w16 = width_of(name, mx)
    v = {'sta': 'z->a', 'stx': 'z->x', 'sty': 'z->y', 'stz': '0'}[name]
    setup, loc = mode_setup(mode, 'write', mx)
    op(code, mx, '%s %s' % (name, mode), length, '{ %s %s }' % (setup, write_val(loc, w16, v)), flow='store')


def gen_rmw(code, mx, name, mode, length):
    w16 = not m8(mx)
    s = '16' if w16 else '8'
    setup, loc = mode_setup(mode, 'rmw', mx)
    if w16:
        wr = 'wwr(z, %s, (uint8_t)(v_ >> 8)); wwr(z, %s, (uint8_t)v_);' % (addr(loc, 1), addr(loc, 0))
    else:
        wr = 'wwr(z, %s, v_);' % addr(loc, 0)
    body = '{ %s %s wio(z); v_ = w_%s%s(z, v_); %s }' % (setup, read_val(loc, w16), name, s, wr)
    op(code, mx, '%s %s' % (name, mode), length, body, flow='store')


# group 1 (ALU) modes by low nibble, for even and odd high nibbles
G1_EVEN = {0x1: ('idpx', 2), 0x3: ('sr', 2), 0x5: ('dp', 2), 0x7: ('ildp', 2), 0x9: ('imm', 2), 0xD: ('abs', 3),
           0xF: ('long', 4)}
G1_ODD = {0x1: ('idpy', 2), 0x2: ('idp', 2), 0x3: ('isry', 2), 0x5: ('dpx', 2), 0x7: ('ildpy', 2), 0x9: ('absy', 3),
          0xD: ('absx', 3), 0xF: ('longx', 4)}
G1_OPS = ['ora', 'and', 'eor', 'adc', 'sta', 'lda', 'cmp', 'sbc']

BRANCH = {0x10: '!(z->p & W_N)', 0x30: '(z->p & W_N)', 0x50: '!(z->p & W_V)', 0x70: '(z->p & W_V)',
          0x90: '!(z->p & W_C)', 0xB0: '(z->p & W_C)', 0xD0: '!(z->p & W_Z)', 0xF0: '(z->p & W_Z)'}


def build_mx(mx):
    M16, X16 = not m8(mx), not x8(mx)
    # ALU group
    for hi in range(16):
        name = G1_OPS[hi >> 1]
        modes = G1_ODD if hi & 1 else G1_EVEN
        for lo, (mode, length) in modes.items():
            code = hi << 4 | lo
            if name == 'sta':
                if mode == 'imm':
                    continue  # $89 is BIT #
                gen_write(code, mx, name, mode, length)
            else:
                gen_read(code, mx, name, mode, length)
    gen_read(0x89, mx, 'bit', 'imm', 2)
    for code, mode, length in ((0x24, 'dp', 2), (0x2C, 'abs', 3), (0x34, 'dpx', 2), (0x3C, 'absx', 3)):
        gen_read(code, mx, 'bit', mode, length)
    # loads and stores of X and Y
    for code, name, mode, length in ((0xA0, 'ldy', 'imm', 2), (0xA4, 'ldy', 'dp', 2), (0xAC, 'ldy', 'abs', 3),
                                     (0xB4, 'ldy', 'dpx', 2), (0xBC, 'ldy', 'absx', 3),
                                     (0xA2, 'ldx', 'imm', 2), (0xA6, 'ldx', 'dp', 2), (0xAE, 'ldx', 'abs', 3),
                                     (0xB6, 'ldx', 'dpy', 2), (0xBE, 'ldx', 'absy', 3),
                                     (0xC0, 'cpy', 'imm', 2), (0xC4, 'cpy', 'dp', 2), (0xCC, 'cpy', 'abs', 3),
                                     (0xE0, 'cpx', 'imm', 2), (0xE4, 'cpx', 'dp', 2), (0xEC, 'cpx', 'abs', 3)):
        gen_read(code, mx, name, mode, length)
    for code, name, mode, length in ((0x84, 'sty', 'dp', 2), (0x8C, 'sty', 'abs', 3), (0x94, 'sty', 'dpx', 2),
                                     (0x86, 'stx', 'dp', 2), (0x8E, 'stx', 'abs', 3), (0x96, 'stx', 'dpy', 2),
                                     (0x64, 'stz', 'dp', 2), (0x74, 'stz', 'dpx', 2), (0x9C, 'stz', 'abs', 3),
                                     (0x9E, 'stz', 'absx', 3)):
        gen_write(code, mx, name, mode, length)
    # read-modify-write
    for base, name in ((0x00, 'asl'), (0x20, 'rol'), (0x40, 'lsr'), (0x60, 'ror'), (0xC0, 'dec'), (0xE0, 'inc')):
        for off, mode, length in ((0x06, 'dp', 2), (0x0E, 'abs', 3), (0x16, 'dpx', 2), (0x1E, 'absx', 3)):
            gen_rmw(base + off, mx, name, mode, length)
    for code, name, mode, length in ((0x04, 'tsb', 'dp', 2), (0x0C, 'tsb', 'abs', 3), (0x14, 'trb', 'dp', 2),
                                     (0x1C, 'trb', 'abs', 3)):
        gen_rmw(code, mx, name, mode, length)
    sa = '16' if M16 else '8'
    for code, name in ((0x0A, 'asl'), (0x2A, 'rol'), (0x4A, 'lsr'), (0x6A, 'ror'), (0x1A, 'inc'), (0x3A, 'dec')):
        if M16:
            body = 'wio(z); z->a = w_%s16(z, z->a);' % name
        else:
            body = 'wio(z); z->a = (uint16_t)((z->a & 0xFF00) | w_%s8(z, (uint8_t)z->a));' % name
        op(code, mx, name + ' a', 1, body)
    # index increments
    for code, r, d in ((0xE8, 'x', '+'), (0xC8, 'y', '+'), (0xCA, 'x', '-'), (0x88, 'y', '-')):
        if X16:
            body = 'wio(z); z->%s = (uint16_t)(z->%s %s 1); wnz16(z, z->%s);' % (r, r, d, r)
        else:
            body = 'wio(z); z->%s = (uint8_t)(z->%s %s 1); wnz8(z, (uint8_t)z->%s);' % (r, r, d, r)
        op(code, mx, ('in' if d == '+' else 'de') + r, 1, body)
    # transfers
    def to_idx(dst, src):
        if X16:
            return 'wio(z); z->%s = %s; wnz16(z, z->%s);' % (dst, src, dst)
        return 'wio(z); z->%s = (uint8_t)%s; wnz8(z, (uint8_t)z->%s);' % (dst, src, dst)

    def to_a(src):
        if M16:
            return 'wio(z); z->a = %s; wnz16(z, z->a);' % src
        return 'wio(z); z->a = (uint16_t)((z->a & 0xFF00) | (uint8_t)%s); wnz8(z, (uint8_t)z->a);' % src
    op(0xAA, mx, 'tax', 1, to_idx('x', 'z->a'))
    op(0xA8, mx, 'tay', 1, to_idx('y', 'z->a'))
    op(0xBA, mx, 'tsx', 1, to_idx('x', 'z->s'))
    op(0x9B, mx, 'txy', 1, to_idx('y', 'z->x'))
    op(0xBB, mx, 'tyx', 1, to_idx('x', 'z->y'))
    op(0x8A, mx, 'txa', 1, to_a('z->x'))
    op(0x98, mx, 'tya', 1, to_a('z->y'))
    op(0x9A, mx, 'txs', 1, 'wio(z); if (z->e) z->s = (uint16_t)(0x100 | (z->x & 0xFF)); else z->s = z->x;')
    op(0x1B, mx, 'tcs', 1, 'wio(z); z->s = z->a; wfixs(z);')
    op(0x3B, mx, 'tsc', 1, 'wio(z); z->a = z->s; wnz16(z, z->a);')
    op(0x5B, mx, 'tcd', 1, 'wio(z); z->d = z->a; wnz16(z, z->d);')
    op(0x7B, mx, 'tdc', 1, 'wio(z); z->a = z->d; wnz16(z, z->a);')
    op(0xEB, mx, 'xba', 1, 'wio(z); wio(z); z->a = (uint16_t)(z->a << 8 | z->a >> 8); wnz8(z, (uint8_t)z->a);')
    # flags
    for code, body in ((0x18, 'z->p &= (uint8_t)~W_C;'), (0x38, 'z->p |= W_C;'), (0xD8, 'z->p &= (uint8_t)~W_D;'),
                       (0xF8, 'z->p |= W_D;'), (0x78, 'z->p |= W_I;'), (0xB8, 'z->p &= (uint8_t)~W_V;')):
        op(code, mx, 'flag', 1, 'wio(z); ' + body)
    op(0x58, mx, 'cli', 1, 'wio(z); z->p &= (uint8_t)~W_I;', flow='store')
    op(0xC2, mx, 'rep', 2, 'wio(z); wsetp(z, (uint8_t)(z->p & ~@B1));', flow='rep')
    op(0xE2, mx, 'sep', 2, 'wio(z); wsetp(z, (uint8_t)(z->p | @B1));', flow='sep')
    op(0xFB, mx, 'xce', 1, 'wio(z); { int c_ = z->p & W_C; z->p = (uint8_t)((z->p & ~W_C) | (z->e ? W_C : 0)); '
                           'z->e = (uint8_t)c_; if (c_) { wsetp(z, z->p); z->s = (uint16_t)(0x100 | (z->s & 0xFF)); } }',
       flow='dyn')
    op(0xEA, mx, 'nop', 1, 'wio(z);')
    op(0x42, mx, 'wdm', 2, '(void)0;', flow='end')
    # stack
    if M16:
        op(0x48, mx, 'pha', 1, 'wio(z); wpush(z, (uint8_t)(z->a >> 8)); wpush(z, (uint8_t)z->a);', flow='store')
        op(0x68, mx, 'pla', 1, 'wio(z); wio(z); z->a = wpull(z); z->a |= (uint16_t)(wpull(z) << 8); wnz16(z, z->a);')
    else:
        op(0x48, mx, 'pha', 1, 'wio(z); wpush(z, (uint8_t)z->a);', flow='store')
        op(0x68, mx, 'pla', 1, 'wio(z); wio(z); z->a = (uint16_t)((z->a & 0xFF00) | wpull(z)); wnz8(z, (uint8_t)z->a);')
    for code_ph, code_pl, r in ((0xDA, 0xFA, 'x'), (0x5A, 0x7A, 'y')):
        if X16:
            op(code_ph, mx, 'ph' + r, 1, 'wio(z); wpush(z, (uint8_t)(z->%s >> 8)); wpush(z, (uint8_t)z->%s);' % (r, r),
               flow='store')
            op(code_pl, mx, 'pl' + r, 1,
               'wio(z); wio(z); z->%s = wpull(z); z->%s |= (uint16_t)(wpull(z) << 8); wnz16(z, z->%s);' % (r, r, r))
        else:
            op(code_ph, mx, 'ph' + r, 1, 'wio(z); wpush(z, (uint8_t)z->%s);' % r, flow='store')
            op(code_pl, mx, 'pl' + r, 1, 'wio(z); wio(z); z->%s = wpull(z); wnz8(z, (uint8_t)z->%s);' % (r, r))
    op(0x08, mx, 'php', 1, 'wio(z); wpush(z, z->p);', flow='store')
    op(0x8B, mx, 'phb', 1, 'wio(z); wpush(z, z->dbr);', flow='store')
    op(0x4B, mx, 'phk', 1, 'wio(z); wpush(z, z->pbr);', flow='store')
    op(0x0B, mx, 'phd', 1, 'wio(z); wpushN(z, (uint8_t)(z->d >> 8)); wpushN(z, (uint8_t)z->d); wfixs(z);', flow='store')
    op(0x28, mx, 'plp', 1, 'wio(z); wio(z); wsetp(z, wpull(z));', flow='dyn')
    op(0xAB, mx, 'plb', 1, 'wio(z); wio(z); z->dbr = wpullN(z); wnz8(z, z->dbr); wfixs(z);')
    op(0x2B, mx, 'pld', 1,
       'wio(z); wio(z); z->d = wpullN(z); z->d |= (uint16_t)(wpullN(z) << 8); wnz16(z, z->d); wfixs(z);')
    op(0xF4, mx, 'pea', 3, 'wpushN(z, (uint8_t)(@W1 >> 8)); wpushN(z, (uint8_t)@W1); wfixs(z);', flow='store')
    op(0xD4, mx, 'pei', 2, 'wdl(z); { uint16_t v_ = wrd(z, (uint16_t)(z->d + @B1)); '
                           'v_ |= (uint16_t)(wrd(z, (uint16_t)(z->d + @B1 + 1)) << 8); '
                           'wpushN(z, (uint8_t)(v_ >> 8)); wpushN(z, (uint8_t)v_); wfixs(z); }', flow='store')
    op(0x62, mx, 'per', 3, 'wio(z); { uint16_t v_ = (uint16_t)(@NEXT + @W1); wpushN(z, (uint8_t)(v_ >> 8)); '
                           'wpushN(z, (uint8_t)v_); wfixs(z); }', flow='store')
    # flow
    for code, cond in BRANCH.items():
        op(code, mx, 'branch', 2, 'if (%s) { uint16_t t_ = (uint16_t)(@NEXT + (int8_t)@B1); '
                                  'if (z->e && ((t_ ^ @NEXT) & 0xFF00)) wio(z); wio(z); z->pc = t_; }' % cond,
           flow='cjump', target='rel8')
    op(0x80, mx, 'bra', 2, '{ uint16_t t_ = (uint16_t)(@NEXT + (int8_t)@B1); '
                           'if (z->e && ((t_ ^ @NEXT) & 0xFF00)) wio(z); wio(z); z->pc = t_; }', flow='jump', target='rel8')
    op(0x82, mx, 'brl', 3, 'wio(z); z->pc = (uint16_t)(@NEXT + @W1);', flow='jump', target='rel16')
    op(0x4C, mx, 'jmp', 3, 'z->pc = @W1;', flow='jump', target='abs')
    op(0x5C, mx, 'jml', 4, 'z->pbr = (uint8_t)(@L1 >> 16); z->pc = (uint16_t)@L1;', flow='jump', target='long')
    op(0x6C, mx, 'jmp ()', 3, '{ uint16_t t_ = wrd(z, @W1); t_ |= (uint16_t)(wrd(z, (uint16_t)(@W1 + 1)) << 8); z->pc = t_; }',
       flow='dyn')
    op(0x7C, mx, 'jmp (,x)', 3, 'wio(z); { uint32_t b_ = (uint32_t)z->pbr << 16; '
                                'uint16_t t_ = wrd(z, b_ | (uint16_t)(@W1 + z->x)); '
                                't_ |= (uint16_t)(wrd(z, b_ | (uint16_t)(@W1 + z->x + 1)) << 8); z->pc = t_; }', flow='dyn')
    op(0xDC, mx, 'jml []', 3, '{ uint16_t t_ = wrd(z, @W1); t_ |= (uint16_t)(wrd(z, (uint16_t)(@W1 + 1)) << 8); '
                              'z->pbr = wrd(z, (uint16_t)(@W1 + 2)); z->pc = t_; }', flow='dyn')
    op(0x20, mx, 'jsr', 3, 'wio(z); { uint16_t r_ = (uint16_t)(@NEXT - 1); wpush(z, (uint8_t)(r_ >> 8)); '
                           'wpush(z, (uint8_t)r_); } z->pc = @W1;', flow='call', target='abs')
    op(0x22, mx, 'jsl', 4, '{ uint16_t r_ = (uint16_t)(@NEXT - 1); wpushN(z, z->pbr); wio(z); '
                           'wpushN(z, (uint8_t)(r_ >> 8)); wpushN(z, (uint8_t)r_); wfixs(z); } '
                           'z->pbr = (uint8_t)(@L1 >> 16); z->pc = (uint16_t)@L1;', flow='call', target='long')
    op(0xFC, mx, 'jsr (,x)', 3, '{ uint16_t r_ = (uint16_t)(@NEXT - 1); wpushN(z, (uint8_t)(r_ >> 8)); '
                                'wpushN(z, (uint8_t)r_); wio(z); uint32_t b_ = (uint32_t)z->pbr << 16; '
                                'uint16_t t_ = wrd(z, b_ | (uint16_t)(@W1 + z->x)); '
                                't_ |= (uint16_t)(wrd(z, b_ | (uint16_t)(@W1 + z->x + 1)) << 8); wfixs(z); z->pc = t_; }',
       flow='dyn')
    op(0x60, mx, 'rts', 1, 'wio(z); wio(z); { uint16_t t_ = wpull(z); t_ |= (uint16_t)(wpull(z) << 8); wio(z); '
                           'z->pc = (uint16_t)(t_ + 1); }', flow='dyn')
    op(0x6B, mx, 'rtl', 1, 'wio(z); wio(z); { uint16_t t_ = wpullN(z); t_ |= (uint16_t)(wpullN(z) << 8); '
                           'z->pbr = wpullN(z); wfixs(z); z->pc = (uint16_t)(t_ + 1); }', flow='dyn')
    op(0x40, mx, 'rti', 1, 'wio(z); wio(z); wsetp(z, wpull(z)); { uint16_t t_ = wpull(z); '
                           't_ |= (uint16_t)(wpull(z) << 8); z->pc = t_; if (!z->e) z->pbr = wpull(z); }', flow='dyn')
    # BRK, COP, WDM and STP hardly occur in real code: the walker takes them for data and stops there
    op(0x00, mx, 'brk', 2, 'w_interrupt(z, z->e ? 0xFFFE : 0xFFE6, z->p);', flow='end')
    op(0x02, mx, 'cop', 2, 'w_interrupt(z, z->e ? 0xFFF4 : 0xFFE4, z->p);', flow='end')
    op(0xCB, mx, 'wai', 1, 'wio(z); wio(z); wio(z); z->waiting = 1;', flow='dyn')
    op(0xDB, mx, 'stp', 1, 'wio(z); wio(z); wio(z); z->stopped = 1;', flow='end')
    # block moves: one byte per run; the instruction repeats until A wraps
    for code, d, name in ((0x54, '+', 'mvn'), (0x44, '-', 'mvp')):
        idx = '(uint16_t)(z->%%s %s 1)' % d if X16 else '(uint8_t)(z->%%s %s 1)' % d
        op(code, mx, name, 3, '{ z->dbr = (uint8_t)@B1; uint8_t v_ = wrd(z, (uint32_t)@B2 << 16 | z->x); '
                              'wwr(z, (uint32_t)@B1 << 16 | z->y, v_); wio(z); wio(z); '
                              'z->x = %s; z->y = %s; if (z->a--) z->pc = @PC; }' % (idx % 'x', idx % 'y'),
           flow='cjump', target='self')


def build():
    for mx in range(4):
        build_mx(mx)
    missing = [hex(c) for c in range(1024) if c not in OPS]
    assert not missing, missing


def interp_body(b):
    out = (b.replace('@PC', 'pc0').replace('@NEXT', 'next').replace('@W1', 'w1').replace('@L1', 'l1')
           .replace('@B1', 'b1').replace('@B2', 'b2'))
    assert '@' not in out, out
    return out


FLOWS = {'seq': 0, 'jump': 1, 'cjump': 2, 'call': 3, 'dyn': 4, 'store': 5, 'rep': 6, 'sep': 7, 'end': 8}
TARGETS = {'none': 0, 'abs': 1, 'rel8': 2, 'rel16': 3, 'long': 4, 'self': 5}


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def write(root):
    lens = ','.join(str(OPS[c]['len']) for c in range(1024))
    w = ['// Generated by tools/gen_w65.py. Do not edit.', '#include "w65.h"', '',
         'const unsigned char pg_w65_len[1024] = {%s};' % lens, '',
         'void w65_exec(w65 *z) {',
         '    uint16_t pc0 = z->pc;',
         '    uint32_t bank = (uint32_t)z->pbr << 16;',
         '    int code = wrd(z, bank | pc0) | ((z->p >> 4) & 3) << 8;',
         '    int n = pg_w65_len[code];',
         '    uint8_t b1 = 0, b2 = 0, b3 = 0;',
         '    if (n > 1) b1 = wrd(z, bank | (uint16_t)(pc0 + 1));',
         '    if (n > 2) b2 = wrd(z, bank | (uint16_t)(pc0 + 2));',
         '    if (n > 3) b3 = wrd(z, bank | (uint16_t)(pc0 + 3));',
         '    uint16_t w1 = (uint16_t)(b1 | b2 << 8);',
         '    uint32_t l1 = (uint32_t)w1 | (uint32_t)b3 << 16;',
         '    uint16_t next = (uint16_t)(pc0 + n);',
         '    z->pc = next;',
         '    (void)b1; (void)b2; (void)w1; (void)l1; (void)next;',
         '    switch (code) {']
    for c in range(1024):
        h = OPS[c]
        w.append('    case 0x%03X: { %s } break;  // %s' % (c, interp_body(h['body']), h['name']))
    w.append('    }')
    w.append('}')
    open(root + '/w65816/w65.c', 'w').write('\n'.join(w) + '\n')

    t = ['// Generated by tools/gen_w65.py. Do not edit.',
         '// 65C816 opcodes for the recompiler, entry mx * 256 + opcode: body, length, flow, target kind.',
         'typedef struct { const char *body; unsigned char len, flow, target; } pg_w65_op;',
         'static const pg_w65_op pg_w65_ops[1024] = {']
    for c in range(1024):
        h = OPS[c]
        t.append('    {%s, %d, %d, %d},  // %03X %s' % (c_str(h['body']), h['len'], FLOWS[h['flow']], TARGETS[h['target']],
                                                     c, h['name']))
    t.append('};')
    open(root + '/recomp/w65_ops.inc', 'w').write('\n'.join(t) + '\n')
    print(len(OPS), 'opcode forms')


if __name__ == '__main__':
    build()
    write(sys.argv[1] if len(sys.argv) > 1 else '.')
