#!/usr/bin/env python3
"""Generates the 68000 interpreter (m68k/m68k.c) and the recompiler's table
(recomp/m68k_ops.inc) from one set of instruction bodies.

Every opcode word maps to a handler. A handler is one instruction form with
its addressing modes fixed; register numbers stay as tokens:
  @RY  register in bits 0-2      @RX  register in bits 9-11
  @X0..@X9  extension words (uint16) in order
  @PC  address of the instruction   @NEXT  address after it
  @OP  the opcode word
The interpreter fills them at run time; the recompiler bakes them in.
Flows (for the recompiler): seq, jump, cjump, call, dyn, fault; targets:
none, rel (Bcc/BSR/BRA), dbcc, ea (JMP/JSR with a static mode).
"""
import sys

SIZES = {0: ('b', 8), 1: ('w', 16), 2: ('l', 32)}
CT = {8: 'uint8_t', 16: 'uint16_t', 32: 'uint32_t'}

# addressing modes by index: 0 Dn 1 An 2 (An) 3 (An)+ 4 -(An) 5 d16(An)
# 6 d8(An,Xn) 7 abs.w 8 abs.l 9 d16(PC) 10 d8(PC,Xn) 11 #imm
ALL = set(range(12))
DATA = ALL - {1}
MEM = ALL - {0, 1}
ALT = {0, 1, 2, 3, 4, 5, 6, 7, 8}
DATA_ALT = {0, 2, 3, 4, 5, 6, 7, 8}
MEM_ALT = {2, 3, 4, 5, 6, 7, 8}
CONTROL = {2, 5, 6, 7, 8, 9, 10}
CTRL_ALT = {2, 5, 6, 7, 8}


def mode_of(m, r):
    return m if m < 7 else 7 + r if r <= 4 else None


def ea_bits(mode):
    """(mode field, reg field or None) for an addressing mode index."""
    if mode < 7:
        return mode, None
    return 7, mode - 7


def ext_words(mode, bits):
    if mode in (5, 6, 7, 9, 10):
        return 1
    if mode == 8:
        return 2
    if mode == 11:
        return 2 if bits == 32 else 1
    return 0


class Operand:
    """An effective address operand. reg: token ('@RY'/'@RX') for modes 0-6."""

    def __init__(self, mode, reg, bits, xi, tag):
        self.mode, self.reg, self.bits, self.xi, self.tag = mode, reg, bits, xi, tag
        self.n = ext_words(mode, bits)
        self.addr = None if mode in (0, 1, 11) else 'ea_' + tag

    def setup(self):
        """C statements computing the address (with (An)+/-(An) side effects)."""
        m, r, b, x, t = self.mode, self.reg, self.bits, self.xi, self.tag
        step = b // 8
        if m in (0, 1, 11):
            return ''
        a = 'ea_' + t
        self.addr = a
        if m == 2:
            return 'uint32_t %s = z->a[%s];' % (a, r)
        if m == 3:
            inc = '((%s) == 7 ? 2 : 1)' % r if step == 1 else str(step)
            return 'uint32_t %s = z->a[%s]; z->a[%s] += %s;' % (a, r, r, inc)
        if m == 4:
            dec = '((%s) == 7 ? 2 : 1)' % r if step == 1 else str(step)
            return 'z->a[%s] -= %s; uint32_t %s = z->a[%s];' % (r, dec, a, r)
        if m == 5:
            return 'uint32_t %s = z->a[%s] + (uint32_t)(int32_t)(int16_t)@X%d;' % (a, r, x)
        if m == 6:
            return 'uint32_t %s = ea_index(z, z->a[%s], @X%d);' % (a, r, x)
        if m == 7:
            return 'uint32_t %s = (uint32_t)(int32_t)(int16_t)@X%d;' % (a, x)
        if m == 8:
            return 'uint32_t %s = ((uint32_t)@X%d << 16) | @X%d;' % (a, x, x + 1)
        if m == 9:
            return 'uint32_t %s = @PC + 2 + %d + (uint32_t)(int32_t)(int16_t)@X%d;' % (a, 2 * x, x)
        if m == 10:
            return 'uint32_t %s = ea_index(z, @PC + 2 + %d, @X%d);' % (a, 2 * x, x)
        raise ValueError(m)

    def read(self, bits=None):
        b = bits or self.bits
        m, r = self.mode, self.reg
        if m == 0:
            return '(%s)z->d[%s]' % (CT[b], r)
        if m == 1:
            return '(%s)z->a[%s]' % (CT[b], r)
        if m == 11:
            if b == 8:
                return '(uint8_t)@X%d' % self.xi
            if b == 16:
                return '(uint16_t)@X%d' % self.xi
            return '(((uint32_t)@X%d << 16) | @X%d)' % (self.xi, self.xi + 1)
        return 'rd%d(z, %s)' % (b, self.addr)

    def write(self, val, bits=None):
        b = bits or self.bits
        m, r = self.mode, self.reg
        if m == 0:
            if b == 8:
                return 'set_d8(z, %s, %s);' % (r, val)
            if b == 16:
                return 'set_d16(z, %s, %s);' % (r, val)
            return 'z->d[%s] = %s;' % (r, val)
        if m == 1:
            return 'z->a[%s] = %s;' % (r, val)
        return 'wr%d(z, %s, (%s)(%s));' % (b, self.addr, CT[b], val)


HANDLERS = []      # dicts: body, ext, flow, target, cyc, name
OPMAP = [0] * 65536  # opcode -> handler index + 1 (0 = illegal)
_index = {}


def add_handler(name, body, ext, flow='seq', target='none', cyc=4, key=None):
    k = key or (name, body, ext, flow, target)
    if k in _index:
        return _index[k]
    h = dict(name=name, body=body, ext=ext, flow=flow, target=target, cyc=cyc)
    HANDLERS.append(h)
    _index[k] = len(HANDLERS) - 1
    return len(HANDLERS) - 1


def assign(op, h):
    if not OPMAP[op]:
        OPMAP[op] = h + 1


def ea_cost(mode, bits):
    if mode in (0, 1):
        return 0
    base = {2: 4, 3: 4, 4: 6, 5: 8, 6: 10, 7: 8, 8: 12, 9: 8, 10: 10, 11: 4}[mode]
    return base + (4 if bits == 32 else 0)


def each_ea(allowed, fixed_bits=0x003F):
    """Yield (mode, ea field bits) for the EA in bits 0-5."""
    for m in range(8):
        for r in range(8):
            if m < 7 and r:
                continue  # register forms: one entry, register filled in by assign_ea
            mode = m if m < 7 else mode_of(m, r)
            if mode is None or mode not in allowed:
                continue
            yield mode, (m << 3) | r


def reg_token(mode, which='@RY'):
    return which if mode < 7 else None


# ---------------------------------------------------------------------------
# Instruction families

def gen_imm_ops():
    names = {0: 'or', 1: 'and', 2: 'sub', 3: 'add', 5: 'eor', 6: 'cmp'}
    for k, n in names.items():
        for s in range(3):
            sz, bits = SIZES[s]
            for mode, eab in each_ea(DATA_ALT):
                imm = Operand(11, None, bits, 0, 's')
                dst = Operand(mode, reg_token(mode), bits, imm.n, 'd')
                ext = imm.n + dst.n
                pre = dst.setup()
                d, sv = dst.read(), imm.read()
                if n == 'or':
                    body = '%s { uint32_t r = logic(z, %s | %s, %d); %s }' % (pre, d, sv, bits, dst.write('r'))
                elif n == 'and':
                    body = '%s { uint32_t r = logic(z, %s & %s, %d); %s }' % (pre, d, sv, bits, dst.write('r'))
                elif n == 'eor':
                    body = '%s { uint32_t r = logic(z, %s ^ %s, %d); %s }' % (pre, d, sv, bits, dst.write('r'))
                elif n == 'add':
                    body = '%s { uint32_t r = op_add(z, %s, %s, 0, %d, 1, 0); %s }' % (pre, d, sv, bits, dst.write('r'))
                elif n == 'sub':
                    body = '%s { uint32_t r = op_sub(z, %s, %s, 0, %d, 1, 0); %s }' % (pre, d, sv, bits, dst.write('r'))
                else:
                    body = '%s op_cmp(z, %s, %s, %d);' % (pre, d, sv, bits)
                h = add_handler('%si.%s' % (n, sz), body, ext, cyc=8 + ea_cost(mode, bits) * (1 if n == 'cmp' else 2) + (4 if bits == 32 else 0))
                for r in range(8) if mode < 7 else [None]:
                    pass
                op = (k << 9) | (s << 6) | eab
                assign_ea(op, mode, h)
    # to CCR / SR
    for k, n, sym in ((0, 'or', '|'), (1, 'and', '&'), (5, 'eor', '^')):
        h = add_handler(n + 'i_ccr', 'z->sr = (uint16_t)((z->sr & 0xFF00) | ((z->sr %s @X0) & 0x1F));' % sym, 1, cyc=20)
        assign((k << 9) | 0x003C, h)
        h = add_handler(n + 'i_sr', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else set_sr(z, (uint16_t)(z->sr %s @X0));' % sym, 1,
                        flow='fault', cyc=20)
        assign((k << 9) | 0x007C, h)


def assign_ea(op_base, mode, h):
    """Assign the opcodes for an EA whose register is in bits 0-2."""
    if mode < 7:
        for r in range(8):
            assign(op_base | r, h)
    else:
        assign(op_base, h)


def gen_bitops():
    names = ['btst', 'bchg', 'bclr', 'bset']
    for t, n in enumerate(names):
        for dynamic in (1, 0):
            allowed = (DATA if t == 0 else DATA_ALT) if dynamic else ((DATA - {11}) if t == 0 else DATA_ALT)
            for mode, eab in each_ea(allowed):
                bits = 32 if mode == 0 else 8
                xi = 0 if dynamic else 1
                dst = Operand(mode, reg_token(mode), bits, xi, 'd')
                ext = (0 if dynamic else 1) + dst.n
                num = 'z->d[@RX]' if dynamic else '@X0'
                pre = dst.setup()
                v = dst.read()
                bit = '(1u << ((%s) & %d))' % (num, bits - 1)
                body = '%s { uint32_t v = %s, b = %s; if (v & b) z->sr &= (uint16_t)~SR_Z; else z->sr |= SR_Z;' % (pre, v, bit)
                if t == 1:
                    body += ' %s' % dst.write('v ^ b')
                elif t == 2:
                    body += ' %s' % dst.write('v & ~b')
                elif t == 3:
                    body += ' %s' % dst.write('v | b')
                body += ' }'
                h = add_handler('%s.%s' % (n, 'd' if dynamic else 'i'), body, ext, cyc=(6 if t == 0 else 8) + ea_cost(mode, bits) + (4 if not dynamic else 0))
                if dynamic:
                    for rx in range(8):
                        assign_ea((rx << 9) | 0x0100 | (t << 6) | eab, mode, h)
                else:
                    assign_ea(0x0800 | (t << 6) | eab, mode, h)


def gen_movep():
    for opm in range(4):
        w = opm & 1  # 0 word 1 long
        to_mem = opm >= 2
        cnt = 4 if w else 2
        if to_mem:
            parts = ' '.join('wr8(z, a + %d, (uint8_t)(z->d[@RX] >> %d));' % (2 * i, 8 * (cnt - 1 - i)) for i in range(cnt))
            body = '{ uint32_t a = z->a[@RY] + (uint32_t)(int32_t)(int16_t)@X0; %s }' % parts
        else:
            parts = ' | '.join('((uint32_t)rd8(z, a + %d) << %d)' % (2 * i, 8 * (cnt - 1 - i)) for i in range(cnt))
            body = '{ uint32_t a = z->a[@RY] + (uint32_t)(int32_t)(int16_t)@X0; uint32_t v = %s; %s }' % (
                parts, 'z->d[@RX] = v;' if w else 'set_d16(z, @RX, v);')
        h = add_handler('movep', body, 1, cyc=16 if not w else 24)
        for rx in range(8):
            for ry in range(8):
                OPMAP[(rx << 9) | ((4 + opm) << 6) | 0x08 | ry] = h + 1


def gen_move():
    for code, bits in ((1, 8), (3, 16), (2, 32)):
        for smode, seab in each_ea(ALL if bits != 8 else DATA):
            src = Operand(smode, reg_token(smode), bits, 0, 's')
            for dm in range(8):
                for dr in range(8):
                    dmode = mode_of(dm, dr) if dm == 7 else dm
                    if dmode is None:
                        continue
                    if dmode == 1:
                        if bits == 8:
                            continue
                        # MOVEA
                        pre = src.setup()
                        v = src.read()
                        val = '(uint32_t)(int32_t)(int16_t)%s' % v if bits == 16 else v
                        body = '%s z->a[@RX] = %s;' % (pre, val)
                        h = add_handler('movea', body, src.n, cyc=4 + ea_cost(smode, bits))
                    else:
                        if dmode not in DATA_ALT:
                            continue
                        dst = Operand(dmode, '@RX' if dmode < 7 else None, bits, src.n, 'd')
                        pre = src.setup()
                        body = '%s { uint32_t v = %s; %s logic(z, v, %d); %s }' % (pre, src.read(), dst.setup(), bits, dst.write('v'))
                        h = add_handler('move.%d' % bits, body, src.n + dst.n, cyc=4 + ea_cost(smode, bits) + ea_cost(dmode, bits))
                    base = (code << 12) | (dr << 9) | (dm << 6) | seab
                    if dm < 7:
                        for rx in range(8):
                            assign_ea((code << 12) | (rx << 9) | (dm << 6) | seab, smode, h)
                        break  # all dr handled
                    assign_ea(base, smode, h)


def gen_misc4():
    # NEGX, CLR, NEG, NOT, TST
    for code, n in ((0x4000, 'negx'), (0x4200, 'clr'), (0x4400, 'neg'), (0x4600, 'not'), (0x4A00, 'tst')):
        for s in range(3):
            sz, bits = SIZES[s]
            for mode, eab in each_ea(DATA_ALT):
                dst = Operand(mode, reg_token(mode), bits, 0, 'd')
                pre = dst.setup()
                if n == 'negx':
                    body = '%s { uint32_t r = op_sub(z, 0, %s, XBIT(z), %d, 1, 1); %s }' % (pre, dst.read(), bits, dst.write('r'))
                elif n == 'neg':
                    body = '%s { uint32_t r = op_sub(z, 0, %s, 0, %d, 1, 0); %s }' % (pre, dst.read(), bits, dst.write('r'))
                elif n == 'not':
                    body = '%s { uint32_t r = logic(z, ~(uint32_t)%s, %d); %s }' % (pre, dst.read(), bits, dst.write('r'))
                elif n == 'clr':
                    body = '%s (void)%s; logic(z, 0, %d); %s' % (pre, dst.read() if mode >= 2 else '0', bits, dst.write('0'))
                else:
                    body = '%s logic(z, %s, %d);' % (pre, dst.read(), bits)
                h = add_handler('%s.%s' % (n, sz), body, dst.n, cyc=4 + ea_cost(mode, bits) * (1 if n == 'tst' else 2))
                assign_ea(code | (s << 6) | eab, mode, h)
    # MOVE from SR, to CCR, to SR
    for mode, eab in each_ea(DATA_ALT):
        dst = Operand(mode, reg_token(mode), 16, 0, 'd')
        body = '%s %s' % (dst.setup(), dst.write('z->sr'))
        h = add_handler('move_from_sr', body, dst.n, cyc=6 + ea_cost(mode, 16))
        assign_ea(0x40C0 | eab, mode, h)
    for mode, eab in each_ea(DATA):
        src = Operand(mode, reg_token(mode), 16, 0, 's')
        body = '%s z->sr = (uint16_t)((z->sr & 0xFF00) | (%s & 0x1F));' % (src.setup(), src.read())
        h = add_handler('move_to_ccr', body, src.n, cyc=12 + ea_cost(mode, 16))
        assign_ea(0x44C0 | eab, mode, h)
        body = 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else { %s set_sr(z, %s); }' % (src.setup(), src.read())
        h = add_handler('move_to_sr', body, src.n, flow='fault', cyc=12 + ea_cost(mode, 16))
        assign_ea(0x46C0 | eab, mode, h)
    # CHK.w
    for mode, eab in each_ea(DATA):
        src = Operand(mode, reg_token(mode), 16, 0, 's')
        body = ('%s { int16_t b = (int16_t)%s, v = (int16_t)z->d[@RX]; z->sr &= (uint16_t)~(SR_Z | SR_V | SR_C);'
                ' if (!v) z->sr |= SR_Z; if (v < 0) { z->sr |= SR_N; FAULT(z, 6, @NEXT); }'
                ' else if (v > b) { z->sr &= (uint16_t)~SR_N; FAULT(z, 6, @NEXT); } }') % (src.setup(), src.read())
        h = add_handler('chk', body, src.n, flow='fault', cyc=10 + ea_cost(mode, 16))
        for rx in range(8):
            assign_ea(0x4180 | (rx << 9) | eab, mode, h)
    # LEA, PEA
    for mode, eab in each_ea(CONTROL):
        src = Operand(mode, reg_token(mode), 32, 0, 's')
        h = add_handler('lea', '%s z->a[@RX] = %s;' % (src.setup(), src.addr), src.n, cyc=4 + ea_cost(mode, 16))
        for rx in range(8):
            assign_ea(0x41C0 | (rx << 9) | eab, mode, h)
        src = Operand(mode, reg_token(mode), 32, 0, 's')
        h = add_handler('pea', '%s z->a[7] -= 4; wr32(z, z->a[7], %s);' % (src.setup(), src.addr), src.n, cyc=12 + ea_cost(mode, 16))
        assign_ea(0x4840 | eab, mode, h)
    # NBCD
    for mode, eab in each_ea(DATA_ALT):
        dst = Operand(mode, reg_token(mode), 8, 0, 'd')
        body = '%s { uint8_t r = op_sbcd(z, 0, %s); %s }' % (dst.setup(), dst.read(), dst.write('r'))
        h = add_handler('nbcd', body, dst.n, cyc=6 + ea_cost(mode, 8) * 2)
        assign_ea(0x4800 | eab, mode, h)
    # SWAP, EXT
    h = add_handler('swap', 'z->d[@RY] = logic(z, (z->d[@RY] >> 16) | (z->d[@RY] << 16), 32);', 0)
    assign_ea(0x4840, 0, h)
    h = add_handler('ext.w', 'set_d16(z, @RY, logic(z, (uint32_t)(int16_t)(int8_t)z->d[@RY], 16));', 0)
    assign_ea(0x4880, 0, h)
    h = add_handler('ext.l', 'z->d[@RY] = logic(z, (uint32_t)(int32_t)(int16_t)z->d[@RY], 32);', 0)
    assign_ea(0x48C0, 0, h)
    # MOVEM
    for sz, size in ((0, 2), (1, 4)):
        for mode, eab in each_ea(CTRL_ALT | {4}):
            if mode == 4:
                body = 'movem_to_mem(z, @X0, z->a[@RY], %d, 1, @RY);' % size
                n = 0
            else:
                dst = Operand(mode, reg_token(mode), 32, 1, 'd')
                body = '%s movem_to_mem(z, @X0, %s, %d, 0, 0);' % (dst.setup(), dst.addr, size)
                n = dst.n
            h = add_handler('movem_rm', body, 1 + n, cyc=8 + ea_cost(mode, 16))
            assign_ea(0x4880 | (sz << 6) | eab, mode, h)
        for mode, eab in each_ea(CONTROL | {3}):
            if mode == 3:
                body = 'z->a[@RY] = movem_to_reg(z, @X0, z->a[@RY], %d);' % size
                n = 0
            else:
                src = Operand(mode, reg_token(mode), 32, 1, 's')
                body = '%s (void)movem_to_reg(z, @X0, %s, %d);' % (src.setup(), src.addr, size)
                n = src.n
            h = add_handler('movem_mr', body, 1 + n, cyc=12 + ea_cost(mode, 16))
            assign_ea(0x4C80 | (sz << 6) | eab, mode, h)
    # TAS
    for mode, eab in each_ea(DATA_ALT):
        dst = Operand(mode, reg_token(mode), 8, 0, 'd')
        body = '%s { uint8_t v = %s; logic(z, v, 8); %s }' % (dst.setup(), dst.read(), dst.write('v | 0x80'))
        h = add_handler('tas', body, dst.n, cyc=4 + ea_cost(mode, 8) * 2)
        assign_ea(0x4AC0 | eab, mode, h)
    # ILLEGAL
    h = add_handler('illegal', 'FAULT(z, 4, @PC);', 0, flow='fault', cyc=4)
    assign(0x4AFC, h)
    # TRAP
    h = add_handler('trap', 'FAULT(z, 32 + (@OP & 15), @NEXT);', 0, flow='fault', cyc=4)
    for v in range(16):
        assign(0x4E40 | v, h)
    h = add_handler('link', 'z->a[7] -= 4; wr32(z, z->a[7], z->a[@RY]); z->a[@RY] = z->a[7]; z->a[7] += (uint32_t)(int32_t)(int16_t)@X0;', 1, cyc=16)
    assign_ea(0x4E50, 0, h)
    h = add_handler('unlk', 'z->a[7] = z->a[@RY]; z->a[@RY] = rd32(z, z->a[7]); if (@RY != 7) z->a[7] += 4;', 0, cyc=12)
    assign_ea(0x4E58, 0, h)
    h = add_handler('move_to_usp', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else z->usp = z->a[@RY];', 0, flow='fault')
    assign_ea(0x4E60, 0, h)
    h = add_handler('move_from_usp', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else z->a[@RY] = z->usp;', 0, flow='fault')
    assign_ea(0x4E68, 0, h)
    assign(0x4E70, add_handler('reset', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else z->cyc += 128;', 0, flow='fault'))
    assign(0x4E71, add_handler('nop', '(void)0;', 0))
    assign(0x4E72, add_handler('stop', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else { set_sr(z, @X0); z->stopped = 1; }', 1, flow='dyn'))
    assign(0x4E73, add_handler('rte', 'if (!SUPERVISOR(z)) FAULT(z, 8, @PC); else { uint16_t s = rd16(z, z->a[7]); uint32_t p = rd32(z, z->a[7] + 2); z->a[7] += 6; z->pc = p; set_sr(z, s); }', 0, flow='dyn', cyc=20))
    assign(0x4E75, add_handler('rts', 'z->pc = rd32(z, z->a[7]); z->a[7] += 4;', 0, flow='dyn', cyc=16))
    assign(0x4E76, add_handler('trapv', 'if (z->sr & SR_V) FAULT(z, 7, @NEXT);', 0, flow='fault'))
    assign(0x4E77, add_handler('rtr', '{ uint16_t c = rd16(z, z->a[7]); z->pc = rd32(z, z->a[7] + 2); z->a[7] += 6; z->sr = (uint16_t)((z->sr & 0xFF00) | (c & 0x1F)); }', 0, flow='dyn', cyc=20))
    # JSR, JMP
    for mode, eab in each_ea(CONTROL):
        src = Operand(mode, reg_token(mode), 32, 0, 's')
        static = mode in (7, 8, 9)
        h = add_handler('jsr', '%s z->a[7] -= 4; wr32(z, z->a[7], @NEXT); z->pc = %s;' % (src.setup(), src.addr), src.n,
                        flow='call' if static else 'dyn', target='ea' if static else 'none', cyc=16 + ea_cost(mode, 16))
        assign_ea(0x4E80 | eab, mode, h)
        src = Operand(mode, reg_token(mode), 32, 0, 's')
        h = add_handler('jmp', '%s z->pc = %s;' % (src.setup(), src.addr), src.n,
                        flow='jump' if static else 'dyn', target='ea' if static else 'none', cyc=8 + ea_cost(mode, 16))
        assign_ea(0x4EC0 | eab, mode, h)


def gen_quick():
    for add in (1, 0):
        for s in range(3):
            sz, bits = SIZES[s]
            for mode, eab in each_ea(ALT):
                if mode == 1 and bits == 8:
                    continue
                q = '((((@OP >> 9) & 7) == 0) ? 8 : ((@OP >> 9) & 7))'
                if mode == 1:
                    body = 'z->a[@RY] %s= %s;' % ('+' if add else '-', q)
                    n = 0
                else:
                    dst = Operand(mode, reg_token(mode), bits, 0, 'd')
                    body = '%s { uint32_t r = op_%s(z, %s, %s, 0, %d, 1, 0); %s }' % (
                        dst.setup(), 'add' if add else 'sub', dst.read(), q, bits, dst.write('r'))
                    n = dst.n
                h = add_handler('%sq.%s' % ('add' if add else 'sub', sz), body, n, cyc=4 + ea_cost(mode, bits) * 2)
                for d in range(8):
                    assign_ea(0x5000 | (d << 9) | ((0 if add else 1) << 8) | (s << 6) | eab, mode, h)
    # DBcc before Scc (Scc on An mode is DBcc)
    for c in range(16):
        h = add_handler('dbcc', 'if (!cond(z, %d)) { uint16_t n = (uint16_t)(z->d[@RY] - 1); set_d16(z, @RY, n); if (n != 0xFFFF) z->pc = @PC + 2 + (uint32_t)(int32_t)(int16_t)@X0; }' % c,
                        1, flow='cjump', target='dbcc', cyc=10)
        assign_ea(0x50C8 | (c << 8), 0, h)
        for mode, eab in each_ea(DATA_ALT):
            dst = Operand(mode, reg_token(mode), 8, 0, 'd')
            h = add_handler('scc', '%s %s' % (dst.setup(), dst.write('cond(z, %d) ? 0xFF : 0' % c)), dst.n, cyc=4 + ea_cost(mode, 8) * 2)
            assign_ea(0x50C0 | (c << 8) | eab, mode, h)


def gen_branch():
    for c in range(16):
        # 8-bit displacement in the opcode; 0 means a 16-bit one follows
        if c == 1:
            body8 = 'z->a[7] -= 4; wr32(z, z->a[7], @NEXT); z->pc = @PC + 2 + (uint32_t)(int32_t)(int8_t)(@OP & 0xFF);'
            body16 = 'z->a[7] -= 4; wr32(z, z->a[7], @NEXT); z->pc = @PC + 2 + (uint32_t)(int32_t)(int16_t)@X0;'
            f = 'call'
        elif c == 0:
            body8 = 'z->pc = @PC + 2 + (uint32_t)(int32_t)(int8_t)(@OP & 0xFF);'
            body16 = 'z->pc = @PC + 2 + (uint32_t)(int32_t)(int16_t)@X0;'
            f = 'jump'
        else:
            body8 = 'if (cond(z, %d)) z->pc = @PC + 2 + (uint32_t)(int32_t)(int8_t)(@OP & 0xFF);' % c
            body16 = 'if (cond(z, %d)) z->pc = @PC + 2 + (uint32_t)(int32_t)(int16_t)@X0;' % c
            f = 'cjump'
        h8 = add_handler('b%d.s' % c, body8, 0, flow=f, target='rel', cyc=10)
        h16 = add_handler('b%d.w' % c, body16, 1, flow=f, target='rel', cyc=12)
        for d in range(256):
            OPMAP[0x6000 | (c << 8) | d] = (h16 if d == 0 else h8) + 1
    # MOVEQ
    h = add_handler('moveq', 'z->d[@RX] = logic(z, (uint32_t)(int32_t)(int8_t)(@OP & 0xFF), 32);', 0)
    for rx in range(8):
        for d in range(256):
            if not (d & 0x100):
                OPMAP[0x7000 | (rx << 9) | d] = h + 1


def gen_alu(top, n):
    """OR (8) SUB (9) CMP/EOR (B) AND (C) ADD (D)."""
    for s in range(3):
        sz, bits = SIZES[s]
        # <ea>,Dn
        allowed = ALL if n in ('sub', 'add', 'cmp') else DATA
        for mode, eab in each_ea(allowed):
            if mode == 1 and bits == 8:
                continue
            src = Operand(mode, reg_token(mode), bits, 0, 's')
            d = '(%s)z->d[@RX]' % CT[bits]
            v = src.read()
            if n == 'or':
                core = 'logic(z, %s | %s, %d)' % (d, v, bits)
            elif n == 'and':
                core = 'logic(z, %s & %s, %d)' % (d, v, bits)
            elif n == 'add':
                core = 'op_add(z, %s, %s, 0, %d, 1, 0)' % (d, v, bits)
            elif n == 'sub':
                core = 'op_sub(z, %s, %s, 0, %d, 1, 0)' % (d, v, bits)
            else:
                core = None
            if core:
                wr = {8: 'set_d8(z, @RX, r);', 16: 'set_d16(z, @RX, r);', 32: 'z->d[@RX] = r;'}[bits]
                body = '%s { uint32_t r = %s; %s }' % (src.setup(), core, wr)
            else:
                body = '%s op_cmp(z, %s, %s, %d);' % (src.setup(), d, v, bits)
            h = add_handler('%s.%s ea,d' % (n, sz), body, src.n, cyc=4 + ea_cost(mode, bits) + (2 if bits == 32 else 0))
            for rx in range(8):
                assign_ea((top << 12) | (rx << 9) | (s << 6) | eab, mode, h)
        # Dn,<ea>
        if n == 'cmp':
            n2 = 'eor'
            allowed2 = DATA_ALT
        else:
            n2 = n
            allowed2 = MEM_ALT
        for mode, eab in each_ea(allowed2):
            dst = Operand(mode, reg_token(mode), bits, 0, 'd')
            d, sv = dst.read(), '(%s)z->d[@RX]' % CT[bits]
            if n2 == 'or':
                core = 'logic(z, %s | %s, %d)' % (d, sv, bits)
            elif n2 == 'and':
                core = 'logic(z, %s & %s, %d)' % (d, sv, bits)
            elif n2 == 'eor':
                core = 'logic(z, %s ^ %s, %d)' % (d, sv, bits)
            elif n2 == 'add':
                core = 'op_add(z, %s, %s, 0, %d, 1, 0)' % (d, sv, bits)
            else:
                core = 'op_sub(z, %s, %s, 0, %d, 1, 0)' % (d, sv, bits)
            body = '%s { uint32_t r = %s; %s }' % (dst.setup(), core, dst.write('r'))
            h = add_handler('%s.%s d,ea' % (n2, sz), body, dst.n, cyc=4 + ea_cost(mode, bits) * 2)
            for rx in range(8):
                assign_ea((top << 12) | (rx << 9) | 0x100 | (s << 6) | eab, mode, h)
    # address forms: ADDA SUBA CMPA
    if n in ('add', 'sub', 'cmp'):
        for w, bits in ((0, 16), (1, 32)):
            for mode, eab in each_ea(ALL):
                src = Operand(mode, reg_token(mode), bits, 0, 's')
                v = src.read()
                if bits == 16:
                    v = '(uint32_t)(int32_t)(int16_t)%s' % v
                if n == 'cmp':
                    body = '%s op_cmp(z, z->a[@RX], %s, 32);' % (src.setup(), v)
                else:
                    body = '%s z->a[@RX] %s= %s;' % (src.setup(), '+' if n == 'add' else '-', v)
                h = add_handler('%sa' % n, body, src.n, cyc=8 + ea_cost(mode, bits))
                for rx in range(8):
                    assign_ea((top << 12) | (rx << 9) | (w << 8) | 0xC0 | eab, mode, h)
    # ADDX SUBX (register / -(An))
    if n in ('add', 'sub'):
        for s in range(3):
            sz, bits = SIZES[s]
            step = bits // 8
            f = 'op_add' if n == 'add' else 'op_sub'
            body = 'switch (0) { default: { uint32_t r = %s(z, z->d[@RX], z->d[@RY], XBIT(z), %d, 1, 1); %s } }' % (
                f, bits, {8: 'set_d8(z, @RX, r);', 16: 'set_d16(z, @RX, r);', 32: 'z->d[@RX] = r;'}[bits])
            h = add_handler('%sx.%s' % (n, sz), body, 0, cyc=4 if bits < 32 else 8)
            for rx in range(8):
                assign_ea((top << 12) | (rx << 9) | 0x100 | (s << 6), 0, h)
            dec = lambda r: ('((%s) == 7 ? 2 : 1)' % r) if step == 1 else str(step)
            body = ('{ z->a[@RY] -= %s; uint32_t s = rd%d(z, z->a[@RY]); z->a[@RX] -= %s; uint32_t d = rd%d(z, z->a[@RX]);'
                    ' wr%d(z, z->a[@RX], (%s)%s(z, d, s, XBIT(z), %d, 1, 1)); }') % (dec('@RY'), bits, dec('@RX'), bits, bits, CT[bits], f, bits)
            h = add_handler('%sx.%s m' % (n, sz), body, 0, cyc=18 if bits < 32 else 30)
            for rx in range(8):
                assign_ea((top << 12) | (rx << 9) | 0x108 | (s << 6), 0, h)
    if n == 'cmp':
        for s in range(3):
            sz, bits = SIZES[s]
            step = bits // 8
            inc = lambda r: ('((%s) == 7 ? 2 : 1)' % r) if step == 1 else str(step)
            body = ('{ uint32_t s = rd%d(z, z->a[@RY]); z->a[@RY] += %s; uint32_t d = rd%d(z, z->a[@RX]); z->a[@RX] += %s;'
                    ' op_cmp(z, d, s, %d); }') % (bits, inc('@RY'), bits, inc('@RX'), bits)
            h = add_handler('cmpm.%s' % sz, body, 0, cyc=12 if bits < 32 else 20)
            for rx in range(8):
                assign_ea((top << 12) | (rx << 9) | 0x108 | (s << 6), 0, h)


def gen_muldiv_bcd_exg():
    for top, sign_bit_name in ((0x8, 'div'), (0xC, 'mul')):
        for sign in (0, 1):
            for mode, eab in each_ea(DATA):
                src = Operand(mode, reg_token(mode), 16, 0, 's')
                if sign_bit_name == 'div':
                    body = '%s { uint32_t d = z->d[@RX]; if (!op_div(z, &d, %s, %d)) FAULT(z, 5, @NEXT); else z->d[@RX] = d; }' % (
                        src.setup(), src.read(), sign)
                    h = add_handler('div', body, src.n, flow='fault', cyc=ea_cost(mode, 16) + 4)
                else:
                    body = '%s z->d[@RX] = op_mul(z, z->d[@RX], %s, %d);' % (src.setup(), src.read(), sign)
                    h = add_handler('mul', body, src.n, cyc=ea_cost(mode, 16) + 4)
                for rx in range(8):
                    assign_ea((top << 12) | (rx << 9) | (sign << 8) | 0xC0 | eab, mode, h)
    for top, f in ((0x8, 'op_sbcd'), (0xC, 'op_abcd')):
        h = add_handler(f, 'set_d8(z, @RX, %s(z, (uint8_t)z->d[@RX], (uint8_t)z->d[@RY]));' % f, 0, cyc=6)
        for rx in range(8):
            assign_ea((top << 12) | (rx << 9) | 0x100, 0, h)
        body = ('{ z->a[@RY] -= ((@RY) == 7 ? 2 : 1); uint8_t s = rd8(z, z->a[@RY]); z->a[@RX] -= ((@RX) == 7 ? 2 : 1);'
                ' uint8_t d = rd8(z, z->a[@RX]); wr8(z, z->a[@RX], %s(z, d, s)); }') % f
        h = add_handler(f + ' m', body, 0, cyc=18)
        for rx in range(8):
            assign_ea((top << 12) | (rx << 9) | 0x108, 0, h)
    exg = (('{ uint32_t t = z->d[@RX]; z->d[@RX] = z->d[@RY]; z->d[@RY] = t; }', 0x0140),
           ('{ uint32_t t = z->a[@RX]; z->a[@RX] = z->a[@RY]; z->a[@RY] = t; }', 0x0148),
           ('{ uint32_t t = z->d[@RX]; z->d[@RX] = z->a[@RY]; z->a[@RY] = t; }', 0x0188))
    for body, bitsfield in exg:
        h = add_handler('exg', body, 0, cyc=6)
        for rx in range(8):
            assign_ea(0xC000 | (rx << 9) | bitsfield, 0, h)


def gen_shifts():
    kinds = ['as', 'ls', 'rox', 'ro']
    for left in (0, 1):
        for s in range(3):
            sz, bits = SIZES[s]
            for t in range(4):
                for ir in (0, 1):
                    cnt = '(int)(z->d[(@OP >> 9) & 7] & 63)' if ir else '((((@OP >> 9) & 7) == 0) ? 8 : (int)((@OP >> 9) & 7))'
                    wr = {8: 'set_d8(z, @RY, r);', 16: 'set_d16(z, @RY, r);', 32: 'z->d[@RY] = r;'}[bits]
                    body = '{ uint32_t r = op_shift(z, %d, %d, z->d[@RY], %s, %d); %s }' % (t, left, cnt, bits, wr)
                    h = add_handler('%s%s.%s' % (kinds[t], 'l' if left else 'r', sz), body, 0, cyc=6 + (2 if bits == 32 else 0))
                    for c in range(8):
                        assign_ea(0xE000 | (c << 9) | (left << 8) | (s << 6) | (ir << 5) | (t << 3), 0, h)
        for t in range(4):
            for mode, eab in each_ea(MEM_ALT):
                dst = Operand(mode, reg_token(mode), 16, 0, 'd')
                body = '%s { uint32_t r = op_shift(z, %d, %d, %s, 1, 16); %s }' % (dst.setup(), t, left, dst.read(), dst.write('r'))
                h = add_handler('%s%s.m' % (kinds[t], 'l' if left else 'r'), body, dst.n, cyc=6 + ea_cost(mode, 16) * 2)
                assign_ea(0xE0C0 | (t << 9) | (left << 8) | eab, mode, h)


def gen_line_af():
    ha = add_handler('linea', 'FAULT(z, 10, @PC);', 0, flow='fault')
    hf = add_handler('linef', 'FAULT(z, 11, @PC);', 0, flow='fault')
    for op in range(0xA000, 0xB000):
        OPMAP[op] = ha + 1
    for op in range(0xF000, 0x10000):
        OPMAP[op] = hf + 1


def build():
    # order matters: specific forms claim their opcodes first (assign keeps the first)
    gen_imm_ops()
    gen_movep()
    gen_bitops()
    gen_move()
    gen_misc4()
    gen_quick()
    gen_branch()
    gen_alu(0x8, 'or')
    gen_alu(0x9, 'sub')
    gen_alu(0xB, 'cmp')
    gen_alu(0xC, 'and')
    gen_alu(0xD, 'add')
    gen_muldiv_bcd_exg()
    gen_shifts()
    gen_line_af()


# ---------------------------------------------------------------------------

def body_interp(b):
    out = b.replace('@RY', 'ry').replace('@RX', 'rx').replace('@PC', 'pc0').replace('@NEXT', 'z->pc').replace('@OP', 'op')
    for i in range(9, -1, -1):
        out = out.replace('@X%d' % i, 'x[%d]' % i)
    assert '@' not in out, out
    return out


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


FLOWS = {'seq': 0, 'jump': 1, 'cjump': 2, 'call': 3, 'dyn': 4, 'fault': 5}
TARGETS = {'none': 0, 'rel': 1, 'dbcc': 2, 'ea': 3}


def runs():
    out = []
    start = 0
    for op in range(1, 65537):
        if op == 65536 or OPMAP[op] != OPMAP[start]:
            out.append((start, op - start, OPMAP[start]))
            start = op
    return out


def write(root):
    w = []
    w.append('// Generated by tools/gen_m68k.py. Do not edit.')
    w.append('#include "m68k.h"')
    w.append('')
    w.append('typedef void (*handler)(m68k *z, uint16_t op, uint32_t pc0, const uint16_t *x, int ry, int rx);')
    for i, h in enumerate(HANDLERS):
        w.append('static void h%d(m68k *z, uint16_t op, uint32_t pc0, const uint16_t *x, int ry, int rx) {  // %s' % (i, h['name']))
        w.append('    (void)op; (void)pc0; (void)x; (void)ry; (void)rx;')
        w.append('    z->cyc += %d;' % h['cyc'])
        w.append('    ' + body_interp(h['body']))
        w.append('}')
    w.append('static const handler handlers[%d] = {%s};' % (len(HANDLERS), ', '.join('h%d' % i for i in range(len(HANDLERS)))))
    w.append('static const unsigned char ext_count[%d] = {%s};' % (len(HANDLERS), ', '.join(str(h['ext']) for h in HANDLERS)))
    w.append('#include "../recomp/m68k_ops.inc"')
    w.append('')
    w.append('static uint16_t map[65536];')
    w.append('static int map_ready;')
    w.append('const uint16_t *m68k_opmap(void) {')
    w.append('    if (!map_ready) {')
    w.append('        for (unsigned i = 0; i < sizeof pg_m68k_runs / sizeof pg_m68k_runs[0]; i++)')
    w.append('            for (unsigned k = 0; k < pg_m68k_runs[i][1]; k++) map[pg_m68k_runs[i][0] + k] = (uint16_t)pg_m68k_runs[i][2];')
    w.append('        map_ready = 1;')
    w.append('    }')
    w.append('    return map;')
    w.append('}')
    w.append('')
    w.append('void m68k_exec(m68k *z) {')
    w.append('    const uint16_t *mp = m68k_opmap();')
    w.append('    uint32_t pc0 = z->pc;')
    w.append('    z->op_pc = pc0;')
    w.append('    uint16_t op = rd16(z, pc0);')
    w.append('    int h = mp[op];')
    w.append('    if (!h) { z->pc = pc0 + 2; z->cyc += 4; m68k_exception(z, 4, pc0); return; }')
    w.append('    h--;')
    w.append('    uint16_t x[10];')
    w.append('    for (int i = 0; i < ext_count[h]; i++) x[i] = rd16(z, pc0 + 2 + 2 * (uint32_t)i);')
    w.append('    z->pc = pc0 + 2 + 2 * (uint32_t)ext_count[h];')
    w.append('    handlers[h](z, op, pc0, x, op & 7, (op >> 9) & 7);')
    w.append('    if (z->pc & 1) z->addr_error = 1;')
    w.append('}')
    open(root + '/m68k/m68k.c', 'w').write('\n'.join(w) + '\n')

    t = []
    t.append('// Generated by tools/gen_m68k.py. Do not edit.')
    t.append('// 68000 handlers for the recompiler: body, extension words, flow, target kind, cycles.')
    t.append('typedef struct { const char *body; unsigned char ext, flow, target; unsigned short cyc; } pg_m68k_handler;')
    t.append('static const pg_m68k_handler pg_m68k_handlers[%d] = {' % len(HANDLERS))
    for h in HANDLERS:
        t.append('    {%s, %d, %d, %d, %d},  // %s' % (c_str(h['body']), h['ext'], FLOWS[h['flow']], TARGETS[h['target']], h['cyc'], h['name']))
    t.append('};')
    rs = runs()
    t.append('// opcode runs: first opcode, count, handler + 1 (0 = illegal)')
    t.append('static const unsigned int pg_m68k_runs[%d][3] = {' % len(rs))
    line = []
    for r in rs:
        line.append('{%d,%d,%d}' % r)
        if len(line) == 12:
            t.append('    ' + ','.join(line) + ',')
            line = []
    if line:
        t.append('    ' + ','.join(line) + ',')
    t.append('};')
    open(root + '/recomp/m68k_ops.inc', 'w').write('\n'.join(t) + '\n')
    print(len(HANDLERS), 'handlers,', len(rs), 'runs,', sum(1 for v in OPMAP if v), 'opcodes')


if __name__ == '__main__':
    build()
    write(sys.argv[1] if len(sys.argv) > 1 else '.')
