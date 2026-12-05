#!/usr/bin/env python3
"""Generates the 8086 interpreter (x86/x86.c) and the recompiler's instruction
table (recomp/x86_ops.inc) from one set of instruction bodies, so recompiled
code runs exactly the interpreter's code with the operands baked in.

Body tokens (replaced by runtime decode in the interpreter, by constants in
recompiled code):
  @RM8 @RM16            read the r/m operand
  @SETRM8( @SETRM16(    write the r/m operand: @SETRM8(value)
  @R8 @R16              register named by the reg field (an lvalue)
  @SR                   segment register named by the reg field (an lvalue)
  @EA @SEG              offset and segment base of a memory operand
  @DSEG                 data segment base (DS or the override) for string/moffs ops
  @IMM8 @IMM16 @SIMM8   immediates (SIMM8: sign-extended to 16 bits)
  @POFF @PSEG           far pointer immediate
  @NEXT                 offset of the next instruction
  @TGT                  relative branch target
  @OPR                  register number in the opcode's low 3 bits
  @OP @REG @REP         opcode, reg field, repeat prefix (0, 0xF2, 0xF3)
Flows: seq, jump (to @TGT), cjump (maybe to @TGT), far (to @PSEG:@POFF),
       call (near, to @TGT), farcall, dyn (anything else: back to dispatch),
       fault (may raise an interrupt: check z->redirected).
"""
import sys

OPS = {}   # opcode -> dict
GRP = {}   # (opcode, reg) -> dict


def op(code, name, body, modrm=False, imm='', flow='seq', cyc=3, mcyc=None):
    d = dict(name=name, body=body, modrm=modrm, imm=imm, flow=flow, cyc=cyc, mcyc=mcyc if mcyc is not None else cyc + 8)
    if isinstance(code, tuple):
        GRP[code] = d
    else:
        OPS[code] = d


ALU = ['add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp']
for i, n in enumerate(ALU):
    b = i * 8
    wr = i != 7
    op(b + 0, n + ' rm8,r8', '{ uint8_t r = alu8(z, %d, @RM8, @R8); %s }' % (i, '@SETRM8(r);' if wr else '(void)r;'), modrm=True, cyc=3, mcyc=16)
    op(b + 1, n + ' rm16,r16', '{ uint16_t r = alu16(z, %d, @RM16, @R16); %s }' % (i, '@SETRM16(r);' if wr else '(void)r;'), modrm=True, cyc=3, mcyc=24)
    op(b + 2, n + ' r8,rm8', '{ uint8_t r = alu8(z, %d, @R8, @RM8); %s }' % (i, '@R8 = r;' if wr else '(void)r;'), modrm=True, cyc=3, mcyc=13)
    op(b + 3, n + ' r16,rm16', '{ uint16_t r = alu16(z, %d, @R16, @RM16); %s }' % (i, '@R16 = r;' if wr else '(void)r;'), modrm=True, cyc=3, mcyc=17)
    op(b + 4, n + ' al,imm8', '{ uint8_t r = alu8(z, %d, B8(z, 0), @IMM8); %s }' % (i, 'B8(z, 0) = r;' if wr else '(void)r;'), imm='b', cyc=4)
    op(b + 5, n + ' ax,imm16', '{ uint16_t r = alu16(z, %d, z->r[AX], @IMM16); %s }' % (i, 'z->r[AX] = r;' if wr else '(void)r;'), imm='w', cyc=4)

for s, sn in enumerate(['es', 'cs', 'ss', 'ds']):
    op(0x06 + s * 8, 'push ' + sn, 'push16(z, z->sreg[%d]);' % s, cyc=14)
    if s == 1:
        op(0x0F, 'pop cs', 'z->sreg[CS] = pop16(z);', flow='dyn', cyc=12)
    else:
        op(0x07 + s * 8, 'pop ' + sn, 'z->sreg[%d] = pop16(z);%s' % (s, ' z->inhibit = 1;' if s == 2 else ''), cyc=12)

op(0x27, 'daa', 'op_daa(z);', cyc=4)
op(0x2F, 'das', 'op_das(z);', cyc=4)
op(0x37, 'aaa', 'op_aaa(z, 0);', cyc=8)
op(0x3F, 'aas', 'op_aaa(z, 1);', cyc=8)

for r in range(8):
    op(0x40 + r, 'inc r16', 'z->r[@OPR] = inc16(z, z->r[@OPR]);', cyc=3)
    op(0x48 + r, 'dec r16', 'z->r[@OPR] = dec16(z, z->r[@OPR]);', cyc=3)
    if r == 4:
        op(0x50 + r, 'push sp', 'push16(z, (uint16_t)(z->r[SP] - 2));', cyc=15)
    else:
        op(0x50 + r, 'push r16', 'push16(z, z->r[@OPR]);', cyc=15)
    op(0x58 + r, 'pop r16', 'z->r[@OPR] = pop16(z);', cyc=12)

for c in range(16):
    for base in (0x60, 0x70):  # 0x60-0x6F are aliases on the 8088
        op(base + c, 'j%x rel8' % c, 'if (cond(z, %d)) z->ip = @TGT;' % c, imm='sb', flow='cjump', cyc=8)

for i, n in enumerate(ALU):
    wr = i != 7
    op((0x80, i), n + ' rm8,imm8', '{ uint8_t r = alu8(z, %d, @RM8, @IMM8); %s }' % (i, '@SETRM8(r);' if wr else '(void)r;'), modrm=True, imm='b', cyc=4, mcyc=17)
    op((0x82, i), n + ' rm8,imm8', '{ uint8_t r = alu8(z, %d, @RM8, @IMM8); %s }' % (i, '@SETRM8(r);' if wr else '(void)r;'), modrm=True, imm='b', cyc=4, mcyc=17)
    op((0x81, i), n + ' rm16,imm16', '{ uint16_t r = alu16(z, %d, @RM16, @IMM16); %s }' % (i, '@SETRM16(r);' if wr else '(void)r;'), modrm=True, imm='w', cyc=4, mcyc=25)
    op((0x83, i), n + ' rm16,simm8', '{ uint16_t r = alu16(z, %d, @RM16, @SIMM8); %s }' % (i, '@SETRM16(r);' if wr else '(void)r;'), modrm=True, imm='b', cyc=4, mcyc=25)

op(0x84, 'test rm8,r8', '(void)logic8(z, @RM8 & @R8);', modrm=True, cyc=3, mcyc=13)
op(0x85, 'test rm16,r16', '(void)logic16(z, @RM16 & @R16);', modrm=True, cyc=3, mcyc=17)
op(0x86, 'xchg rm8,r8', '{ uint8_t t = @RM8; @SETRM8(@R8); @R8 = t; }', modrm=True, cyc=4, mcyc=25)
op(0x87, 'xchg rm16,r16', '{ uint16_t t = @RM16; @SETRM16(@R16); @R16 = t; }', modrm=True, cyc=4, mcyc=33)
op(0x88, 'mov rm8,r8', '@SETRM8(@R8);', modrm=True, cyc=2, mcyc=13)
op(0x89, 'mov rm16,r16', '@SETRM16(@R16);', modrm=True, cyc=2, mcyc=17)
op(0x8A, 'mov r8,rm8', '@R8 = @RM8;', modrm=True, cyc=2, mcyc=12)
op(0x8B, 'mov r16,rm16', '@R16 = @RM16;', modrm=True, cyc=2, mcyc=16)
op(0x8C, 'mov rm16,sreg', '@SETRM16(@SR);', modrm=True, cyc=2, mcyc=17)
op(0x8D, 'lea r16,m', '@R16 = @EA;', modrm=True, cyc=2, mcyc=4)
op(0x8E, 'mov sreg,rm16', '{ uint16_t v = @RM16; @SR = v; if (@REG == 2) z->inhibit = 1; }', modrm=True, cyc=2, mcyc=16)
op(0x8F, 'pop rm16', '{ uint16_t v = pop16(z); @SETRM16(v); }', modrm=True, cyc=12, mcyc=25)

for r in range(8):
    if r == 0:
        op(0x90, 'nop', '(void)0;', cyc=3)
    else:
        op(0x90 + r, 'xchg ax,r16', '{ uint16_t t = z->r[AX]; z->r[AX] = z->r[@OPR]; z->r[@OPR] = t; }', cyc=3)
op(0x98, 'cbw', 'z->r[AX] = (uint16_t)(int16_t)(int8_t)(uint8_t)z->r[AX];', cyc=2)
op(0x99, 'cwd', 'z->r[DX] = (z->r[AX] & 0x8000) ? 0xFFFF : 0;', cyc=5)
op(0x9A, 'call far', 'push16(z, z->sreg[CS]); push16(z, @NEXT); z->sreg[CS] = @PSEG; z->ip = @POFF;', imm='far', flow='farcall', cyc=36)
op(0x9B, 'wait', '(void)0;', cyc=3)
op(0x9C, 'pushf', 'push16(z, (uint16_t)(z->flags | 0xF002));', cyc=14)
op(0x9D, 'popf', 'load_flags(z, pop16(z));', cyc=12)
op(0x9E, 'sahf', 'z->flags = (uint16_t)((z->flags & 0xFF00) | (B8(z, 4) & 0xD5) | 0x02);', cyc=4)
op(0x9F, 'lahf', 'B8(z, 4) = (uint8_t)(z->flags | 0x02);', cyc=4)
op(0xA0, 'mov al,moffs', 'B8(z, 0) = rd8(z, @DSEG, @IMM16);', imm='w', cyc=14)
op(0xA1, 'mov ax,moffs', 'z->r[AX] = rd16(z, @DSEG, @IMM16);', imm='w', cyc=14)
op(0xA2, 'mov moffs,al', 'wr8(z, @DSEG, @IMM16, B8(z, 0));', imm='w', cyc=14)
op(0xA3, 'mov moffs,ax', 'wr16(z, @DSEG, @IMM16, z->r[AX]);', imm='w', cyc=14)
op(0xA4, 'movsb', 'op_movs(z, 1, @REP, @DSEG);', cyc=9)
op(0xA5, 'movsw', 'op_movs(z, 2, @REP, @DSEG);', cyc=9)
op(0xA6, 'cmpsb', 'op_cmps(z, 1, @REP, @DSEG);', cyc=9)
op(0xA7, 'cmpsw', 'op_cmps(z, 2, @REP, @DSEG);', cyc=9)
op(0xA8, 'test al,imm8', '(void)logic8(z, B8(z, 0) & @IMM8);', imm='b', cyc=4)
op(0xA9, 'test ax,imm16', '(void)logic16(z, z->r[AX] & @IMM16);', imm='w', cyc=4)
op(0xAA, 'stosb', 'op_stos(z, 1, @REP);', cyc=9)
op(0xAB, 'stosw', 'op_stos(z, 2, @REP);', cyc=9)
op(0xAC, 'lodsb', 'op_lods(z, 1, @REP, @DSEG);', cyc=9)
op(0xAD, 'lodsw', 'op_lods(z, 2, @REP, @DSEG);', cyc=9)
op(0xAE, 'scasb', 'op_scas(z, 1, @REP);', cyc=9)
op(0xAF, 'scasw', 'op_scas(z, 2, @REP);', cyc=9)
for r in range(8):
    op(0xB0 + r, 'mov r8,imm8', 'B8(z, @OPR) = @IMM8;', imm='b', cyc=4)
    op(0xB8 + r, 'mov r16,imm16', 'z->r[@OPR] = @IMM16;', imm='w', cyc=4)

for c in (0xC0, 0xC2):  # C0 is an 8088 alias of C2
    op(c, 'ret imm16', 'z->ip = pop16(z); z->r[SP] = (uint16_t)(z->r[SP] + @IMM16);', imm='w', flow='dyn', cyc=24)
for c in (0xC1, 0xC3):
    op(c, 'ret', 'z->ip = pop16(z);', flow='dyn', cyc=20)
op(0xC4, 'les', '{ uint16_t o = @RM16, sg = rd16(z, @SEG, (uint16_t)(@EA + 2)); z->r[@REG] = o; z->sreg[ES] = sg; }', modrm=True, cyc=24, mcyc=24)
op(0xC5, 'lds', '{ uint16_t o = @RM16, sg = rd16(z, @SEG, (uint16_t)(@EA + 2)); z->r[@REG] = o; z->sreg[DS] = sg; }', modrm=True, cyc=24, mcyc=24)
op(0xC6, 'mov rm8,imm8', '@SETRM8(@IMM8);', modrm=True, imm='b', cyc=4, mcyc=14)
op(0xC7, 'mov rm16,imm16', '@SETRM16(@IMM16);', modrm=True, imm='w', cyc=4, mcyc=18)
for c in (0xC8, 0xCA):
    op(c, 'retf imm16', 'z->ip = pop16(z); z->sreg[CS] = pop16(z); z->r[SP] = (uint16_t)(z->r[SP] + @IMM16);', imm='w', flow='dyn', cyc=33)
for c in (0xC9, 0xCB):
    op(c, 'retf', 'z->ip = pop16(z); z->sreg[CS] = pop16(z);', flow='dyn', cyc=34)
op(0xCC, 'int3', 'x86_interrupt(z, 3);', flow='dyn', cyc=1)
op(0xCD, 'int imm8', 'x86_interrupt(z, @IMM8);', imm='b', flow='dyn', cyc=1)
op(0xCE, 'into', 'if (z->flags & F_OF) { x86_interrupt(z, 4); z->redirected = 1; }', flow='fault', cyc=4)
op(0xCF, 'iret', 'z->ip = pop16(z); z->sreg[CS] = pop16(z); load_flags(z, pop16(z));', flow='dyn', cyc=44)

SH = ['rol', 'ror', 'rcl', 'rcr', 'shl', 'shr', 'setmo', 'sar']
for i, n in enumerate(SH):
    op((0xD0, i), n + ' rm8,1', '@SETRM8((uint8_t)shift(z, %d, @RM8, 1, 8));' % i, modrm=True, cyc=2, mcyc=23)
    op((0xD1, i), n + ' rm16,1', '@SETRM16((uint16_t)shift(z, %d, @RM16, 1, 16));' % i, modrm=True, cyc=2, mcyc=31)
    op((0xD2, i), n + ' rm8,cl', '{ unsigned c = B8(z, 1); z->cyc += 4 * c; @SETRM8((uint8_t)shift(z, %d, @RM8, c, 8)); }' % i, modrm=True, cyc=8, mcyc=28)
    op((0xD3, i), n + ' rm16,cl', '{ unsigned c = B8(z, 1); z->cyc += 4 * c; @SETRM16((uint16_t)shift(z, %d, @RM16, c, 16)); }' % i, modrm=True, cyc=8, mcyc=36)
op(0xD4, 'aam', 'op_aam(z, @IMM8);', imm='b', flow='fault', cyc=83)
op(0xD5, 'aad', 'op_aad(z, @IMM8);', imm='b', cyc=60)
op(0xD6, 'salc', 'B8(z, 0) = (z->flags & F_CF) ? 0xFF : 0;', cyc=4)
op(0xD7, 'xlat', 'B8(z, 0) = rd8(z, @DSEG, (uint16_t)(z->r[BX] + B8(z, 0)));', cyc=11)
for c in range(0xD8, 0xE0):
    op(c, 'esc', '(void)0;', modrm=True, cyc=2, mcyc=8)
op(0xE0, 'loopnz', 'z->r[CX]--; if (z->r[CX] && !(z->flags & F_ZF)) z->ip = @TGT;', imm='sb', flow='cjump', cyc=8)
op(0xE1, 'loopz', 'z->r[CX]--; if (z->r[CX] && (z->flags & F_ZF)) z->ip = @TGT;', imm='sb', flow='cjump', cyc=8)
op(0xE2, 'loop', 'z->r[CX]--; if (z->r[CX]) z->ip = @TGT;', imm='sb', flow='cjump', cyc=9)
op(0xE3, 'jcxz', 'if (!z->r[CX]) z->ip = @TGT;', imm='sb', flow='cjump', cyc=8)
op(0xE4, 'in al,imm8', 'B8(z, 0) = in8(z, @IMM8);', imm='b', cyc=10)
op(0xE5, 'in ax,imm8', 'z->r[AX] = in16(z, @IMM8);', imm='b', cyc=14)
op(0xE6, 'out imm8,al', 'out8(z, @IMM8, B8(z, 0));', imm='b', cyc=10)
op(0xE7, 'out imm8,ax', 'out16(z, @IMM8, z->r[AX]);', imm='b', cyc=14)
op(0xE8, 'call rel16', 'push16(z, @NEXT); z->ip = @TGT;', imm='sw', flow='call', cyc=23)
op(0xE9, 'jmp rel16', 'z->ip = @TGT;', imm='sw', flow='jump', cyc=15)
op(0xEA, 'jmp far', 'z->sreg[CS] = @PSEG; z->ip = @POFF;', imm='far', flow='far', cyc=15)
op(0xEB, 'jmp rel8', 'z->ip = @TGT;', imm='sb', flow='jump', cyc=15)
op(0xEC, 'in al,dx', 'B8(z, 0) = in8(z, z->r[DX]);', cyc=8)
op(0xED, 'in ax,dx', 'z->r[AX] = in16(z, z->r[DX]);', cyc=12)
op(0xEE, 'out dx,al', 'out8(z, z->r[DX], B8(z, 0));', cyc=8)
op(0xEF, 'out dx,ax', 'out16(z, z->r[DX], z->r[AX]);', cyc=12)
op(0xF4, 'hlt', 'z->halted = 1;', flow='dyn', cyc=2)
op(0xF5, 'cmc', 'z->flags ^= F_CF;', cyc=2)
GRP3 = [
    ('test', 'imm', '(void)logic8(z, @RM8 & @IMM8);', '(void)logic16(z, @RM16 & @IMM16);'),
    ('test', 'imm', '(void)logic8(z, @RM8 & @IMM8);', '(void)logic16(z, @RM16 & @IMM16);'),
    ('not', '', '@SETRM8((uint8_t)~@RM8);', '@SETRM16((uint16_t)~@RM16);'),
    ('neg', '', '@SETRM8(sub8(z, 0, @RM8, 0));', '@SETRM16(sub16(z, 0, @RM16, 0));'),
    ('mul', '', 'mul8(z, @RM8, 0);', 'mul16(z, @RM16, 0);'),
    ('imul', '', 'mul8(z, @RM8, 1);', 'mul16(z, @RM16, 1);'),
    ('div', 'f', 'div8(z, @RM8, 0, 0);', 'div16(z, @RM16, 0, 0);'),
    ('idiv', 'f', 'div8(z, @RM8, 1, @REP);', 'div16(z, @RM16, 1, @REP);'),
]
for i, (n, k, b8, b16) in enumerate(GRP3):
    slow = n in ('mul', 'imul', 'div', 'idiv')
    op((0xF6, i), n + ' rm8', b8, modrm=True, imm='b' if k == 'imm' else '', flow='fault' if k == 'f' else 'seq', cyc=80 if slow else 5, mcyc=90 if slow else 16)
    op((0xF7, i), n + ' rm16', b16, modrm=True, imm='w' if k == 'imm' else '', flow='fault' if k == 'f' else 'seq', cyc=130 if slow else 5, mcyc=140 if slow else 24)
op(0xF8, 'clc', 'z->flags &= (uint16_t)~F_CF;', cyc=2)
op(0xF9, 'stc', 'z->flags |= F_CF;', cyc=2)
op(0xFA, 'cli', 'z->flags &= (uint16_t)~F_IF;', cyc=2)
op(0xFB, 'sti', 'z->flags |= F_IF; z->inhibit = 1;', cyc=2)
op(0xFC, 'cld', 'z->flags &= (uint16_t)~F_DF;', cyc=2)
op(0xFD, 'std', 'z->flags |= F_DF;', cyc=2)
for i in range(8):
    if i == 0:
        b = '@SETRM8(inc8(z, @RM8));'
    elif i == 1:
        b = '@SETRM8(dec8(z, @RM8));'
    else:
        b = None
    if b:
        op((0xFE, i), ['inc', 'dec'][i] + ' rm8', b, modrm=True, cyc=3, mcyc=23)
op((0xFF, 0), 'inc rm16', '@SETRM16(inc16(z, @RM16));', modrm=True, cyc=3, mcyc=23)
op((0xFF, 1), 'dec rm16', '@SETRM16(dec16(z, @RM16));', modrm=True, cyc=3, mcyc=23)
op((0xFF, 2), 'call rm16', '{ uint16_t t = @RM16; push16(z, @NEXT); z->ip = t; }', modrm=True, flow='dyn', cyc=20, mcyc=29)
op((0xFF, 3), 'call far m', '{ uint16_t o = @RM16, s = rd16(z, @SEG, (uint16_t)(@EA + 2)); push16(z, z->sreg[CS]); push16(z, @NEXT); z->sreg[CS] = s; z->ip = o; }', modrm=True, flow='dyn', cyc=53, mcyc=53)
op((0xFF, 4), 'jmp rm16', 'z->ip = @RM16;', modrm=True, flow='dyn', cyc=11, mcyc=18)
op((0xFF, 5), 'jmp far m', '{ uint16_t o = @RM16, s = rd16(z, @SEG, (uint16_t)(@EA + 2)); z->sreg[CS] = s; z->ip = o; }', modrm=True, flow='dyn', cyc=24, mcyc=24)
op((0xFF, 6), 'push rm16', 'push16(z, @RM16);', modrm=True, cyc=15, mcyc=24)
op((0xFF, 7), 'push rm16', 'push16(z, @RM16);', modrm=True, cyc=15, mcyc=24)

GROUPS = [0x80, 0x81, 0x82, 0x83, 0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE, 0xFF]
PREFIXES = [0x26, 0x2E, 0x36, 0x3E, 0xF0, 0xF1, 0xF2, 0xF3]

# ---------------------------------------------------------------------------
# 80286 real mode: the 8088 set with the 186 additions in place of the
# aliases, PUSH SP pushing the old SP, shift counts masked to 5 bits and
# INT 6 for undefined opcodes. 0F (two-byte opcodes) is decoded by hand in
# the interpreter and left to it by the recompiler.

OPS286 = dict(OPS)
GRP286 = dict(GRP)
GROUPS286 = GROUPS + [0xC0, 0xC1]


def op286(code, name, body, modrm=False, imm='', flow='seq', cyc=3, mcyc=None):
    d = dict(name=name, body=body, modrm=modrm, imm=imm, flow=flow, cyc=cyc, mcyc=mcyc if mcyc is not None else cyc + 8)
    if isinstance(code, tuple):
        GRP286[code] = d
    else:
        OPS286[code] = d


del OPS286[0x0F]
op286(0x54, 'push sp', '{ uint16_t v = z->r[SP]; push16(z, v); }', cyc=15)
op286(0x60, 'pusha', 'op_pusha(z);', cyc=36)
op286(0x61, 'popa', 'op_popa(z);', cyc=51)
op286(0x62, 'bound r16,m', '{ int16_t lo = (int16_t)rd16(z, @SEG, @EA), hi = (int16_t)rd16(z, @SEG, (uint16_t)(@EA + 2)), v = (int16_t)@R16; if (v < lo || v > hi) fault_at(z, 5, @THIS); }', modrm=True, flow='fault', cyc=13, mcyc=13)
op286(0x63, 'arpl (invalid in real mode)', 'fault_at(z, 6, @THIS);', modrm=True, flow='fault', cyc=3, mcyc=3)
for c in range(0x64, 0x68):
    OPS286.pop(c, None)
op286(0x68, 'push imm16', 'push16(z, @IMM16);', imm='w', cyc=10)
op286(0x69, 'imul r16,rm16,imm16', '@R16 = imul3(z, @RM16, @IMM16);', modrm=True, imm='w', cyc=21, mcyc=24)
op286(0x6A, 'push simm8', 'push16(z, @SIMM8);', imm='b', cyc=10)
op286(0x6B, 'imul r16,rm16,simm8', '@R16 = imul3(z, @RM16, @SIMM8);', modrm=True, imm='b', cyc=21, mcyc=24)
op286(0x6C, 'insb', 'op_ins(z, 1, @REP);', cyc=5)
op286(0x6D, 'insw', 'op_ins(z, 2, @REP);', cyc=5)
op286(0x6E, 'outsb', 'op_outs(z, 1, @REP, @DSEG);', cyc=5)
op286(0x6F, 'outsw', 'op_outs(z, 2, @REP, @DSEG);', cyc=5)
del OPS286[0xC0]
del OPS286[0xC1]
op286(0xC8, 'enter', 'op_enter(z, @IMM16, (uint8_t)@PSEG);', imm='enter', cyc=15)
op286(0xC9, 'leave', 'op_leave(z);', cyc=5)
for i, n in enumerate(SH):
    op286((0xC0, i), n + ' rm8,imm8', '{ unsigned c = @IMM8 & 31; z->cyc += c; @SETRM8((uint8_t)shift(z, %d, @RM8, c, 8)); }' % i, modrm=True, imm='b', cyc=5, mcyc=8)
    op286((0xC1, i), n + ' rm16,imm8', '{ unsigned c = @IMM8 & 31; z->cyc += c; @SETRM16((uint16_t)shift(z, %d, @RM16, c, 16)); }' % i, modrm=True, imm='b', cyc=5, mcyc=8)
    op286((0xD2, i), n + ' rm8,cl', '{ unsigned c = B8(z, 1) & 31; z->cyc += c; @SETRM8((uint8_t)shift(z, %d, @RM8, c, 8)); }' % i, modrm=True, cyc=5, mcyc=8)
    op286((0xD3, i), n + ' rm16,cl', '{ unsigned c = B8(z, 1) & 31; z->cyc += c; @SETRM16((uint16_t)shift(z, %d, @RM16, c, 16)); }' % i, modrm=True, cyc=5, mcyc=8)

# ---------------------------------------------------------------------------
# Interpreter

INTERP_TOKENS = [
    ('@SETRM8(', 'setrm8(z, &d, '),
    ('@SETRM16(', 'setrm16(z, &d, '),
    ('@RM8', 'getrm8(z, &d)'),
    ('@RM16', 'getrm16(z, &d)'),
    ('@R8', 'B8(z, d.reg)'),
    ('@R16', 'z->r[d.reg]'),
    ('@SR', 'z->sreg[d.reg & 3]'),
    ('@EA', 'd.ea'),
    ('@SEG', 'd.seg'),
    ('@DSEG', 'd.dseg'),
    ('@IMM8', '(uint8_t)d.imm'),
    ('@IMM16', '(uint16_t)d.imm'),
    ('@SIMM8', '(uint16_t)(int16_t)(int8_t)d.imm'),
    ('@POFF', '(uint16_t)d.imm'),
    ('@PSEG', 'd.imm2'),
    ('@NEXT', 'd.next'),
    ('@TGT', '(uint16_t)(d.next + d.imm)'),
    ('@OPR', '(op & 7)'),
    ('@OP', 'op'),
    ('@REG', 'd.reg'),
    ('@REP', 'd.rep'),
    ('@THIS', 'z->op_ip'),
]


def interp_body(b):
    for t, r in INTERP_TOKENS:
        b = b.replace(t, r)
    assert '@' not in b, b
    return b


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


IMM_CODE = {'': 0, 'b': 1, 'w': 2, 'sb': 3, 'sw': 4, 'far': 5, 'enter': 6}
FLOW_CODE = {'seq': 0, 'jump': 1, 'cjump': 2, 'far': 3, 'call': 4, 'farcall': 5, 'dyn': 6, 'fault': 7}


def gen_interp(path):
    out = []
    w = out.append
    w('// Generated by tools/gen_x86.py. Do not edit.')
    w('// 8086 interpreter. The instruction bodies are shared with the recompiler.')
    w('#include "x86.h"')
    w('')
    w('typedef struct {')
    w('    int mod, reg, rm;')
    w('    uint16_t ea;')
    w('    uint32_t seg, dseg;')
    w('    int32_t imm;')
    w('    uint16_t imm2;')
    w('    uint16_t next;')
    w('    int rep;')
    w('} decoded;')
    w('')
    w('static inline uint8_t fetch8(x86 *z) { uint8_t v = rd8(z, SEGB(z, CS), z->ip); z->ip++; return v; }')
    w('static inline uint16_t fetch16(x86 *z) { uint16_t v = rd16(z, SEGB(z, CS), z->ip); z->ip += 2; return v; }')
    w('static inline uint8_t getrm8(x86 *z, decoded *d) { return d->mod == 3 ? B8(z, d->rm) : rd8(z, d->seg, d->ea); }')
    w('static inline uint16_t getrm16(x86 *z, decoded *d) { return d->mod == 3 ? z->r[d->rm] : rd16(z, d->seg, d->ea); }')
    w('static inline void setrm8(x86 *z, decoded *d, uint8_t v) { if (d->mod == 3) B8(z, d->rm) = v; else wr8(z, d->seg, d->ea, v); }')
    w('static inline void setrm16(x86 *z, decoded *d, uint16_t v) { if (d->mod == 3) z->r[d->rm] = v; else wr16(z, d->seg, d->ea, v); }')
    w('')
    w('static void modrm(x86 *z, decoded *d, int ovr) {')
    w('    uint8_t m = fetch8(z);')
    w('    d->mod = m >> 6; d->reg = (m >> 3) & 7; d->rm = m & 7;')
    w('    if (d->mod == 3) return;')
    w('    int16_t disp = 0;')
    w('    if (d->mod == 1) disp = (int8_t)fetch8(z);')
    w('    else if (d->mod == 2 || (d->mod == 0 && d->rm == 6)) disp = (int16_t)fetch16(z);')
    w('    int s = DS;')
    w('    uint16_t ea;')
    w('    switch (d->rm) {')
    w('    case 0: ea = z->r[BX] + z->r[SI]; break;')
    w('    case 1: ea = z->r[BX] + z->r[DI]; break;')
    w('    case 2: ea = z->r[BP] + z->r[SI]; s = SS; break;')
    w('    case 3: ea = z->r[BP] + z->r[DI]; s = SS; break;')
    w('    case 4: ea = z->r[SI]; break;')
    w('    case 5: ea = z->r[DI]; break;')
    w('    case 6: if (d->mod == 0) ea = 0; else { ea = z->r[BP]; s = SS; } break;')
    w('    default: ea = z->r[BX]; break;')
    w('    }')
    w('    d->ea = (uint16_t)(ea + disp);')
    w('    d->seg = SEGB(z, ovr >= 0 ? ovr : s);')
    w('}')
    w('')
    w('static void imm(x86 *z, decoded *d, int kind) {')
    w('    switch (kind) {')
    w('    case 1: d->imm = fetch8(z); break;')
    w('    case 2: d->imm = fetch16(z); break;')
    w('    case 3: d->imm = (int8_t)fetch8(z); break;')
    w('    case 4: d->imm = (int16_t)fetch16(z); break;')
    w('    case 5: d->imm = fetch16(z); d->imm2 = fetch16(z); break;')
    w('    case 6: d->imm = fetch16(z); d->imm2 = fetch8(z); break;')
    w('    }')
    w('}')
    w('')
    gen_exec(w, 'x86_exec88', OPS, GRP, GROUPS, False)
    gen_exec(w, 'x86_exec286', OPS286, GRP286, GROUPS286, True)
    open(path, 'w').write('\n'.join(out) + '\n')


def gen_exec(w, fname, OPS, GRP, GROUPS, is286):
    w('')
    w('void %s(x86 *z) {' % fname)
    w('    decoded d;')
    w('    int ovr = -1;')
    w('    uint8_t op;')
    w('    z->op_cs = z->sreg[CS];')
    w('    z->op_ip = z->ip;')
    w('    d.rep = 0;')
    w('    d.mod = 3;')
    w('    for (;;) {')
    w('        op = fetch8(z);')
    w('        if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E) { ovr = (op >> 3) & 3; z->cyc += 2; continue; }')
    w('        if (op == 0xF2 || op == 0xF3) { d.rep = op; z->cyc += 2; continue; }')
    w('        if (op == 0xF0 || op == 0xF1) { z->cyc += 2; continue; }')
    w('        break;')
    w('    }')
    w('    d.dseg = SEGB(z, ovr >= 0 ? ovr : DS);')
    w('    switch (op) {')
    for code in range(256):
        if code in PREFIXES:
            continue
        if code in GROUPS:
            ents = [GRP.get((code, r)) for r in range(8)]
            w('    case 0x%02X: {' % code)
            w('        modrm(z, &d, ovr);')
            w('        switch (d.reg) {')
            for r, e in enumerate(ents):
                if e is None:
                    continue
                w('        case %d:' % r)
                if e['imm']:
                    w('            imm(z, &d, %d);' % IMM_CODE[e['imm']])
                w('            d.next = z->ip;')
                w('            z->cyc += d.mod == 3 ? %d : %d;' % (e['cyc'], e['mcyc']))
                w('            %s' % interp_body(e['body']))
                w('            break;')
            w('        default: d.next = z->ip; break;')
            w('        }')
            w('        break;')
            w('    }')
            continue
        e = OPS.get(code)
        if e is None:
            continue
        w('    case 0x%02X: {  // %s' % (code, e['name']))
        if e['modrm']:
            w('        modrm(z, &d, ovr);')
        if e['imm']:
            w('        imm(z, &d, %d);' % IMM_CODE[e['imm']])
        w('        d.next = z->ip;')
        if e['modrm']:
            w('        z->cyc += d.mod == 3 ? %d : %d;' % (e['cyc'], e['mcyc']))
        else:
            w('        z->cyc += %d;' % e['cyc'])
        w('        %s' % interp_body(e['body']))
        w('        break;')
        w('    }')
    if is286:
        w('    case 0x0F: {  // two-byte opcodes: SMSW (MSW reads FFF0 in real mode); the rest are undefined here')
        w('        uint8_t op2 = fetch8(z);')
        w('        if (op2 == 0x01) {')
        w('            modrm(z, &d, ovr);')
        w('            if (d.reg == 4) { z->cyc += 3; setrm16(z, &d, 0xFFF0); break; }')
        w('        }')
        w('        fault_at(z, 6, z->op_ip);')
        w('        break;')
        w('    }')
        w('    default:')
        w('        fault_at(z, 6, z->op_ip);')
        w('        break;')
    else:
        w('    default:')
        w('        z->cyc += 2;')
        w('        break;')
    w('    }')
    w('    (void)d.next;')
    w('}')


def gen_table(path):
    out = []
    w = out.append
    w('// Generated by tools/gen_x86.py. Do not edit.')
    w('// Per-opcode decode info and bodies for the 8086 recompiler (pg_x86_*) and')
    w('// its 80286 real-mode variant (pg_x286_*).')
    w('typedef struct { const char *body; unsigned char modrm, imm, flow, cyc, mcyc, valid; } pg_x86_op;')
    gen_tables(w, 'pg_x86', OPS, GRP, GROUPS)
    gen_tables(w, 'pg_x286', OPS286, GRP286, GROUPS286)
    open(path, 'w').write('\n'.join(out) + '\n')


def gen_tables(w, pre, OPS, GRP, GROUPS):
    w('static const pg_x86_op %s_ops[256] = {' % pre)
    for code in range(256):
        e = OPS.get(code)
        if code in GROUPS:
            w('    /* %02X group */ {0, 1, 0, 0, 0, 0, 2},' % code)
        elif e is None:
            w('    /* %02X */ {0, 0, 0, 0, 0, 0, 0},' % code)
        else:
            w('    /* %02X %s */ {%s, %d, %d, %d, %d, %d, 1},' % (code, e['name'], c_str(e['body']), int(e['modrm']), IMM_CODE[e['imm']], FLOW_CODE[e['flow']], min(e['cyc'], 255), min(e['mcyc'], 255)))
    w('};')
    w('static const unsigned char %s_group_index[256] = {' % pre)
    idx = {g: i for i, g in enumerate(GROUPS)}
    w('    ' + ', '.join(str(idx.get(c, 255)) for c in range(256)))
    w('};')
    w('static const pg_x86_op %s_groups[%d][8] = {' % (pre, len(GROUPS)))
    for g in GROUPS:
        w('    { // %02X' % g)
        for r in range(8):
            e = GRP.get((g, r))
            if e is None:
                w('        {0, 1, 0, 0, 2, 2, 0},')
            else:
                w('        {%s, 1, %d, %d, %d, %d, 1},' % (c_str(e['body']), IMM_CODE[e['imm']], FLOW_CODE[e['flow']], min(e['cyc'], 255), min(e['mcyc'], 255)))
        w('    },')
    w('};')


if __name__ == '__main__':
    root = sys.argv[1] if len(sys.argv) > 1 else '.'
    gen_interp(root + '/x86/x86.c')
    gen_table(root + '/recomp/x86_ops.inc')
