// 6502 interpreter (NES 2A03 flavour) for PocketGen.
// Each case body uses only helpers from m6502rt.h; the recompiler lifts these
// bodies verbatim (tools/gen_m6502_snippets.py), so keep operand reads as
// nextb(z)/nextw(z) and one per operand, in order.
#include "m6502.h"

void m6502_exec(m6502* const z, uint8_t opcode) {
  z->cyc += m6502_cycles[opcode];
  switch (opcode) {
  case 0x00: op_brk(z); break; // brk
  case 0x01: { uint16_t a = am_indx(z, nextb(z)); op_ora(z, rb(z, a)); } break; // ora indx
  case 0x02: z->jammed = 1; z->pc--; break; // jam
  case 0x03: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo indx
  case 0x04: (void)rb(z, nextb(z)); break; // nop* zp
  case 0x05: { uint16_t a = nextb(z); op_ora(z, rb(z, a)); } break; // ora zp
  case 0x06: RMW(z, nextb(z), op_asl); break; // asl zp
  case 0x07: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo zp
  case 0x08: op_php(z); break; // php
  case 0x09: { op_ora(z, nextb(z)); } break; // ora imm
  case 0x0A: z->a = op_asl(z, z->a); break; // asl a
  case 0x0B: { op_and(z, nextb(z)); z->p = (uint8_t)((z->p & ~FC) | (z->a >> 7)); } break; // anc
  case 0x0C: (void)rb(z, nextw(z)); break; // nop* abs
  case 0x0D: { uint16_t a = nextw(z); op_ora(z, rb(z, a)); } break; // ora abs
  case 0x0E: RMW(z, nextw(z), op_asl); break; // asl abs
  case 0x0F: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo abs
  case 0x10: branch(z, !(z->p & FN), (int8_t)nextb(z)); break; // branch
  case 0x11: { uint16_t a = am_indy_r(z, nextb(z)); op_ora(z, rb(z, a)); } break; // ora indy
  case 0x12: z->jammed = 1; z->pc--; break; // jam
  case 0x13: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo indy
  case 0x14: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0x15: { uint16_t a = am_zpx(z, nextb(z)); op_ora(z, rb(z, a)); } break; // ora zpx
  case 0x16: RMW(z, am_zpx(z, nextb(z)), op_asl); break; // asl zpx
  case 0x17: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo zpx
  case 0x18: z->p &= ~FC; break; // clc
  case 0x19: { uint16_t a = am_absy_r(z, nextw(z)); op_ora(z, rb(z, a)); } break; // ora absy
  case 0x1A:  break; // nop*
  case 0x1B: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo absy
  case 0x1C: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0x1D: { uint16_t a = am_absx_r(z, nextw(z)); op_ora(z, rb(z, a)); } break; // ora absx
  case 0x1E: RMW(z, am_absx(z, nextw(z)), op_asl); break; // asl absx
  case 0x1F: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_asl(z, v_); wb(z, ad_, v_); op_ora(z, v_); } break; // slo absx
  case 0x20: { uint16_t t = nextw(z); push16(z, (uint16_t)(z->pc - 1)); z->pc = t; } break; // jsr
  case 0x21: { uint16_t a = am_indx(z, nextb(z)); op_and(z, rb(z, a)); } break; // and indx
  case 0x22: z->jammed = 1; z->pc--; break; // jam
  case 0x23: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla indx
  case 0x24: { uint16_t a = nextb(z); op_bit(z, rb(z, a)); } break; // bit zp
  case 0x25: { uint16_t a = nextb(z); op_and(z, rb(z, a)); } break; // and zp
  case 0x26: RMW(z, nextb(z), op_rol); break; // rol zp
  case 0x27: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla zp
  case 0x28: op_plp(z); break; // plp
  case 0x29: { op_and(z, nextb(z)); } break; // and imm
  case 0x2A: z->a = op_rol(z, z->a); break; // rol a
  case 0x2B: { op_and(z, nextb(z)); z->p = (uint8_t)((z->p & ~FC) | (z->a >> 7)); } break; // anc
  case 0x2C: { uint16_t a = nextw(z); op_bit(z, rb(z, a)); } break; // bit abs
  case 0x2D: { uint16_t a = nextw(z); op_and(z, rb(z, a)); } break; // and abs
  case 0x2E: RMW(z, nextw(z), op_rol); break; // rol abs
  case 0x2F: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla abs
  case 0x30: branch(z, (z->p & FN) != 0, (int8_t)nextb(z)); break; // branch
  case 0x31: { uint16_t a = am_indy_r(z, nextb(z)); op_and(z, rb(z, a)); } break; // and indy
  case 0x32: z->jammed = 1; z->pc--; break; // jam
  case 0x33: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla indy
  case 0x34: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0x35: { uint16_t a = am_zpx(z, nextb(z)); op_and(z, rb(z, a)); } break; // and zpx
  case 0x36: RMW(z, am_zpx(z, nextb(z)), op_rol); break; // rol zpx
  case 0x37: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla zpx
  case 0x38: z->p |= FC; break; // sec
  case 0x39: { uint16_t a = am_absy_r(z, nextw(z)); op_and(z, rb(z, a)); } break; // and absy
  case 0x3A:  break; // nop*
  case 0x3B: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla absy
  case 0x3C: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0x3D: { uint16_t a = am_absx_r(z, nextw(z)); op_and(z, rb(z, a)); } break; // and absx
  case 0x3E: RMW(z, am_absx(z, nextw(z)), op_rol); break; // rol absx
  case 0x3F: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_rol(z, v_); wb(z, ad_, v_); op_and(z, v_); } break; // rla absx
  case 0x40: op_rti(z); break; // rti
  case 0x41: { uint16_t a = am_indx(z, nextb(z)); op_eor(z, rb(z, a)); } break; // eor indx
  case 0x42: z->jammed = 1; z->pc--; break; // jam
  case 0x43: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre indx
  case 0x44: (void)rb(z, nextb(z)); break; // nop* zp
  case 0x45: { uint16_t a = nextb(z); op_eor(z, rb(z, a)); } break; // eor zp
  case 0x46: RMW(z, nextb(z), op_lsr); break; // lsr zp
  case 0x47: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre zp
  case 0x48: push(z, z->a); break; // pha
  case 0x49: { op_eor(z, nextb(z)); } break; // eor imm
  case 0x4A: z->a = op_lsr(z, z->a); break; // lsr a
  case 0x4B: { op_and(z, nextb(z)); z->a = op_lsr(z, z->a); } break; // alr
  case 0x4C: z->pc = nextw(z); break; // jmp abs
  case 0x4D: { uint16_t a = nextw(z); op_eor(z, rb(z, a)); } break; // eor abs
  case 0x4E: RMW(z, nextw(z), op_lsr); break; // lsr abs
  case 0x4F: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre abs
  case 0x50: branch(z, !(z->p & FV), (int8_t)nextb(z)); break; // branch
  case 0x51: { uint16_t a = am_indy_r(z, nextb(z)); op_eor(z, rb(z, a)); } break; // eor indy
  case 0x52: z->jammed = 1; z->pc--; break; // jam
  case 0x53: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre indy
  case 0x54: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0x55: { uint16_t a = am_zpx(z, nextb(z)); op_eor(z, rb(z, a)); } break; // eor zpx
  case 0x56: RMW(z, am_zpx(z, nextb(z)), op_lsr); break; // lsr zpx
  case 0x57: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre zpx
  case 0x58: z->p &= ~FI; break; // cli
  case 0x59: { uint16_t a = am_absy_r(z, nextw(z)); op_eor(z, rb(z, a)); } break; // eor absy
  case 0x5A:  break; // nop*
  case 0x5B: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre absy
  case 0x5C: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0x5D: { uint16_t a = am_absx_r(z, nextw(z)); op_eor(z, rb(z, a)); } break; // eor absx
  case 0x5E: RMW(z, am_absx(z, nextw(z)), op_lsr); break; // lsr absx
  case 0x5F: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_lsr(z, v_); wb(z, ad_, v_); op_eor(z, v_); } break; // sre absx
  case 0x60: z->pc = (uint16_t)(pop16(z) + 1); break; // rts
  case 0x61: { uint16_t a = am_indx(z, nextb(z)); op_adc(z, rb(z, a)); } break; // adc indx
  case 0x62: z->jammed = 1; z->pc--; break; // jam
  case 0x63: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra indx
  case 0x64: (void)rb(z, nextb(z)); break; // nop* zp
  case 0x65: { uint16_t a = nextb(z); op_adc(z, rb(z, a)); } break; // adc zp
  case 0x66: RMW(z, nextb(z), op_ror); break; // ror zp
  case 0x67: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra zp
  case 0x68: z->a = pop(z); nz(z, z->a); break; // pla
  case 0x69: { op_adc(z, nextb(z)); } break; // adc imm
  case 0x6A: z->a = op_ror(z, z->a); break; // ror a
  case 0x6B: { op_and(z, nextb(z)); z->a = (uint8_t)((z->a >> 1) | ((z->p & FC) << 7)); nz(z, z->a); z->p = (uint8_t)((z->p & ~(FC | FV)) | ((z->a >> 6) & 1) | (((z->a >> 6) ^ (z->a >> 5)) & 1 ? FV : 0)); } break; // arr
  case 0x6C: op_jmp_ind(z, nextw(z)); break; // jmp ind
  case 0x6D: { uint16_t a = nextw(z); op_adc(z, rb(z, a)); } break; // adc abs
  case 0x6E: RMW(z, nextw(z), op_ror); break; // ror abs
  case 0x6F: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra abs
  case 0x70: branch(z, (z->p & FV) != 0, (int8_t)nextb(z)); break; // branch
  case 0x71: { uint16_t a = am_indy_r(z, nextb(z)); op_adc(z, rb(z, a)); } break; // adc indy
  case 0x72: z->jammed = 1; z->pc--; break; // jam
  case 0x73: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra indy
  case 0x74: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0x75: { uint16_t a = am_zpx(z, nextb(z)); op_adc(z, rb(z, a)); } break; // adc zpx
  case 0x76: RMW(z, am_zpx(z, nextb(z)), op_ror); break; // ror zpx
  case 0x77: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra zpx
  case 0x78: z->p |= FI; break; // sei
  case 0x79: { uint16_t a = am_absy_r(z, nextw(z)); op_adc(z, rb(z, a)); } break; // adc absy
  case 0x7A:  break; // nop*
  case 0x7B: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra absy
  case 0x7C: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0x7D: { uint16_t a = am_absx_r(z, nextw(z)); op_adc(z, rb(z, a)); } break; // adc absx
  case 0x7E: RMW(z, am_absx(z, nextw(z)), op_ror); break; // ror absx
  case 0x7F: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_ror(z, v_); wb(z, ad_, v_); op_adc(z, v_); } break; // rra absx
  case 0x80: (void)nextb(z); break; // nop* imm
  case 0x81: wb(z, am_indx(z, nextb(z)), z->a); break; // sta indx
  case 0x82: (void)nextb(z); break; // nop* imm
  case 0x83: wb(z, am_indx(z, nextb(z)), (uint8_t)(z->a & z->x)); break; // sax indx
  case 0x84: wb(z, nextb(z), z->y); break; // sty zp
  case 0x85: wb(z, nextb(z), z->a); break; // sta zp
  case 0x86: wb(z, nextb(z), z->x); break; // stx zp
  case 0x87: wb(z, nextb(z), (uint8_t)(z->a & z->x)); break; // sax zp
  case 0x88: z->y--; nz(z, z->y); break; // dey
  case 0x89: (void)nextb(z); break; // nop* imm
  case 0x8A: z->a = z->x; nz(z, z->a); break; // txa
  case 0x8B: { z->a = (uint8_t)((z->a | 0xEE) & z->x & nextb(z)); nz(z, z->a); } break; // ane
  case 0x8C: wb(z, nextw(z), z->y); break; // sty abs
  case 0x8D: wb(z, nextw(z), z->a); break; // sta abs
  case 0x8E: wb(z, nextw(z), z->x); break; // stx abs
  case 0x8F: wb(z, nextw(z), (uint8_t)(z->a & z->x)); break; // sax abs
  case 0x90: branch(z, !(z->p & FC), (int8_t)nextb(z)); break; // branch
  case 0x91: wb(z, am_indy(z, nextb(z)), z->a); break; // sta indy
  case 0x92: z->jammed = 1; z->pc--; break; // jam
  case 0x93: { uint16_t ad_ = am_indy(z, nextb(z)); wb(z, ad_, (uint8_t)(z->a & z->x & ((ad_ >> 8) + 1))); } break; // sha indy
  case 0x94: wb(z, am_zpx(z, nextb(z)), z->y); break; // sty zpx
  case 0x95: wb(z, am_zpx(z, nextb(z)), z->a); break; // sta zpx
  case 0x96: wb(z, am_zpy(z, nextb(z)), z->x); break; // stx zpy
  case 0x97: wb(z, am_zpy(z, nextb(z)), (uint8_t)(z->a & z->x)); break; // sax zpy
  case 0x98: z->a = z->y; nz(z, z->a); break; // tya
  case 0x99: wb(z, am_absy(z, nextw(z)), z->a); break; // sta absy
  case 0x9A: z->s = z->x; break; // txs
  case 0x9B: { uint16_t ad_ = am_absy(z, nextw(z)); z->s = (uint8_t)(z->a & z->x); wb(z, ad_, (uint8_t)(z->s & ((ad_ >> 8) + 1))); } break; // tas
  case 0x9C: { uint16_t ad_ = am_absx(z, nextw(z)); wb(z, ad_, (uint8_t)(z->y & ((ad_ >> 8) + 1))); } break; // shy
  case 0x9D: wb(z, am_absx(z, nextw(z)), z->a); break; // sta absx
  case 0x9E: { uint16_t ad_ = am_absy(z, nextw(z)); wb(z, ad_, (uint8_t)(z->x & ((ad_ >> 8) + 1))); } break; // shx
  case 0x9F: { uint16_t ad_ = am_absy(z, nextw(z)); wb(z, ad_, (uint8_t)(z->a & z->x & ((ad_ >> 8) + 1))); } break; // sha absy
  case 0xA0: { z->y = nextb(z); nz(z, z->y); } break; // ldy imm
  case 0xA1: { uint16_t a = am_indx(z, nextb(z)); z->a = rb(z, a); nz(z, z->a); } break; // lda indx
  case 0xA2: { z->x = nextb(z); nz(z, z->x); } break; // ldx imm
  case 0xA3: { uint16_t a = am_indx(z, nextb(z)); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax indx
  case 0xA4: { uint16_t a = nextb(z); z->y = rb(z, a); nz(z, z->y); } break; // ldy zp
  case 0xA5: { uint16_t a = nextb(z); z->a = rb(z, a); nz(z, z->a); } break; // lda zp
  case 0xA6: { uint16_t a = nextb(z); z->x = rb(z, a); nz(z, z->x); } break; // ldx zp
  case 0xA7: { uint16_t a = nextb(z); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax zp
  case 0xA8: z->y = z->a; nz(z, z->y); break; // tay
  case 0xA9: { z->a = nextb(z); nz(z, z->a); } break; // lda imm
  case 0xAA: z->x = z->a; nz(z, z->x); break; // tax
  case 0xAB: { z->a = z->x = (uint8_t)((z->a | 0xEE) & nextb(z)); nz(z, z->a); } break; // lxa
  case 0xAC: { uint16_t a = nextw(z); z->y = rb(z, a); nz(z, z->y); } break; // ldy abs
  case 0xAD: { uint16_t a = nextw(z); z->a = rb(z, a); nz(z, z->a); } break; // lda abs
  case 0xAE: { uint16_t a = nextw(z); z->x = rb(z, a); nz(z, z->x); } break; // ldx abs
  case 0xAF: { uint16_t a = nextw(z); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax abs
  case 0xB0: branch(z, (z->p & FC) != 0, (int8_t)nextb(z)); break; // branch
  case 0xB1: { uint16_t a = am_indy_r(z, nextb(z)); z->a = rb(z, a); nz(z, z->a); } break; // lda indy
  case 0xB2: z->jammed = 1; z->pc--; break; // jam
  case 0xB3: { uint16_t a = am_indy_r(z, nextb(z)); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax indy
  case 0xB4: { uint16_t a = am_zpx(z, nextb(z)); z->y = rb(z, a); nz(z, z->y); } break; // ldy zpx
  case 0xB5: { uint16_t a = am_zpx(z, nextb(z)); z->a = rb(z, a); nz(z, z->a); } break; // lda zpx
  case 0xB6: { uint16_t a = am_zpy(z, nextb(z)); z->x = rb(z, a); nz(z, z->x); } break; // ldx zpy
  case 0xB7: { uint16_t a = am_zpy(z, nextb(z)); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax zpy
  case 0xB8: z->p &= ~FV; break; // clv
  case 0xB9: { uint16_t a = am_absy_r(z, nextw(z)); z->a = rb(z, a); nz(z, z->a); } break; // lda absy
  case 0xBA: z->x = z->s; nz(z, z->x); break; // tsx
  case 0xBB: { uint8_t v_ = rb(z, am_absy_r(z, nextw(z))); z->a = z->x = z->s = (uint8_t)(v_ & z->s); nz(z, z->a); } break; // las
  case 0xBC: { uint16_t a = am_absx_r(z, nextw(z)); z->y = rb(z, a); nz(z, z->y); } break; // ldy absx
  case 0xBD: { uint16_t a = am_absx_r(z, nextw(z)); z->a = rb(z, a); nz(z, z->a); } break; // lda absx
  case 0xBE: { uint16_t a = am_absy_r(z, nextw(z)); z->x = rb(z, a); nz(z, z->x); } break; // ldx absy
  case 0xBF: { uint16_t a = am_absy_r(z, nextw(z)); z->a = z->x = rb(z, a); nz(z, z->a); } break; // lax absy
  case 0xC0: { op_cmp(z, z->y, nextb(z)); } break; // cpy imm
  case 0xC1: { uint16_t a = am_indx(z, nextb(z)); op_cmp(z, z->a, rb(z, a)); } break; // cmp indx
  case 0xC2: (void)nextb(z); break; // nop* imm
  case 0xC3: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp indx
  case 0xC4: { uint16_t a = nextb(z); op_cmp(z, z->y, rb(z, a)); } break; // cpy zp
  case 0xC5: { uint16_t a = nextb(z); op_cmp(z, z->a, rb(z, a)); } break; // cmp zp
  case 0xC6: RMW(z, nextb(z), op_dec); break; // dec zp
  case 0xC7: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp zp
  case 0xC8: z->y++; nz(z, z->y); break; // iny
  case 0xC9: { op_cmp(z, z->a, nextb(z)); } break; // cmp imm
  case 0xCA: z->x--; nz(z, z->x); break; // dex
  case 0xCB: { uint8_t v_ = nextb(z); uint8_t t_ = (uint8_t)(z->a & z->x); z->p = (uint8_t)((z->p & ~FC) | (t_ >= v_ ? FC : 0)); z->x = (uint8_t)(t_ - v_); nz(z, z->x); } break; // axs
  case 0xCC: { uint16_t a = nextw(z); op_cmp(z, z->y, rb(z, a)); } break; // cpy abs
  case 0xCD: { uint16_t a = nextw(z); op_cmp(z, z->a, rb(z, a)); } break; // cmp abs
  case 0xCE: RMW(z, nextw(z), op_dec); break; // dec abs
  case 0xCF: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp abs
  case 0xD0: branch(z, !(z->p & FZ), (int8_t)nextb(z)); break; // branch
  case 0xD1: { uint16_t a = am_indy_r(z, nextb(z)); op_cmp(z, z->a, rb(z, a)); } break; // cmp indy
  case 0xD2: z->jammed = 1; z->pc--; break; // jam
  case 0xD3: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp indy
  case 0xD4: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0xD5: { uint16_t a = am_zpx(z, nextb(z)); op_cmp(z, z->a, rb(z, a)); } break; // cmp zpx
  case 0xD6: RMW(z, am_zpx(z, nextb(z)), op_dec); break; // dec zpx
  case 0xD7: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp zpx
  case 0xD8: z->p &= ~FD; break; // cld
  case 0xD9: { uint16_t a = am_absy_r(z, nextw(z)); op_cmp(z, z->a, rb(z, a)); } break; // cmp absy
  case 0xDA:  break; // nop*
  case 0xDB: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp absy
  case 0xDC: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0xDD: { uint16_t a = am_absx_r(z, nextw(z)); op_cmp(z, z->a, rb(z, a)); } break; // cmp absx
  case 0xDE: RMW(z, am_absx(z, nextw(z)), op_dec); break; // dec absx
  case 0xDF: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_dec(z, v_); wb(z, ad_, v_); op_cmp(z, z->a, v_); } break; // dcp absx
  case 0xE0: { op_cmp(z, z->x, nextb(z)); } break; // cpx imm
  case 0xE1: { uint16_t a = am_indx(z, nextb(z)); op_sbc(z, rb(z, a)); } break; // sbc indx
  case 0xE2: (void)nextb(z); break; // nop* imm
  case 0xE3: { uint16_t ad_ = am_indx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc indx
  case 0xE4: { uint16_t a = nextb(z); op_cmp(z, z->x, rb(z, a)); } break; // cpx zp
  case 0xE5: { uint16_t a = nextb(z); op_sbc(z, rb(z, a)); } break; // sbc zp
  case 0xE6: RMW(z, nextb(z), op_inc); break; // inc zp
  case 0xE7: { uint16_t ad_ = nextb(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc zp
  case 0xE8: z->x++; nz(z, z->x); break; // inx
  case 0xE9: { op_sbc(z, nextb(z)); } break; // sbc imm
  case 0xEA:  break; // nop
  case 0xEB: op_sbc(z, nextb(z)); break; // sbc*
  case 0xEC: { uint16_t a = nextw(z); op_cmp(z, z->x, rb(z, a)); } break; // cpx abs
  case 0xED: { uint16_t a = nextw(z); op_sbc(z, rb(z, a)); } break; // sbc abs
  case 0xEE: RMW(z, nextw(z), op_inc); break; // inc abs
  case 0xEF: { uint16_t ad_ = nextw(z); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc abs
  case 0xF0: branch(z, (z->p & FZ) != 0, (int8_t)nextb(z)); break; // branch
  case 0xF1: { uint16_t a = am_indy_r(z, nextb(z)); op_sbc(z, rb(z, a)); } break; // sbc indy
  case 0xF2: z->jammed = 1; z->pc--; break; // jam
  case 0xF3: { uint16_t ad_ = am_indy(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc indy
  case 0xF4: (void)rb(z, am_zpx(z, nextb(z))); break; // nop* zpx
  case 0xF5: { uint16_t a = am_zpx(z, nextb(z)); op_sbc(z, rb(z, a)); } break; // sbc zpx
  case 0xF6: RMW(z, am_zpx(z, nextb(z)), op_inc); break; // inc zpx
  case 0xF7: { uint16_t ad_ = am_zpx(z, nextb(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc zpx
  case 0xF8: z->p |= FD; break; // sed
  case 0xF9: { uint16_t a = am_absy_r(z, nextw(z)); op_sbc(z, rb(z, a)); } break; // sbc absy
  case 0xFA:  break; // nop*
  case 0xFB: { uint16_t ad_ = am_absy(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc absy
  case 0xFC: (void)rb(z, am_absx_r(z, nextw(z))); break; // nop* absx
  case 0xFD: { uint16_t a = am_absx_r(z, nextw(z)); op_sbc(z, rb(z, a)); } break; // sbc absx
  case 0xFE: RMW(z, am_absx(z, nextw(z)), op_inc); break; // inc absx
  case 0xFF: { uint16_t ad_ = am_absx(z, nextw(z)); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); v_ = op_inc(z, v_); wb(z, ad_, v_); op_sbc(z, v_); } break; // isc absx
  }
}

void m6502_init(m6502* const z) {
  z->cyc = 0;
  z->a = z->x = z->y = 0;
  z->s = 0xFD;
  z->p = FU | FI;
  z->nmi_pending = z->irq_line = z->jammed = 0;
  z->pc = (uint16_t)(rb(z, 0xFFFC) | (rb(z, 0xFFFD) << 8));
  z->cyc = 7;
}

// Takes a pending NMI, or an IRQ when enabled.
void m6502_take_interrupts(m6502* const z) {
  uint16_t vec;
  if (z->nmi_pending) {
    z->nmi_pending = 0;
    vec = 0xFFFA;
  } else if (z->irq_line && !(z->p & FI)) {
    vec = 0xFFFE;
  } else {
    return;
  }
  z->jammed = 0;
  push16(z, z->pc);
  push(z, (uint8_t)((z->p & ~FB) | FU));
  z->p |= FI;
  z->pc = (uint16_t)(rb(z, vec) | (rb(z, (uint16_t)(vec + 1)) << 8));
  z->cyc += 7;
}

void m6502_step(m6502* const z) {
  if (z->nmi_pending || (z->irq_line && !(z->p & FI))) {
    m6502_take_interrupts(z);
    return;
  }
  if (z->jammed) { z->cyc += 2; return; }
  m6502_exec(z, nextb(z));
}
