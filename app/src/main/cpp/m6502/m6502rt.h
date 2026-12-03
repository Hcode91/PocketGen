// 6502 runtime shared by the PocketGen interpreter and by recompiled game code.
// NES flavour (Ricoh 2A03): the D flag can be set but ADC/SBC stay binary.
// Written for PocketGen. Case bodies in m6502.c call only these helpers, so
// the recompiler can lift them verbatim (see tools/gen_m6502_snippets.py).
#ifndef PG_M6502RT_H
#define PG_M6502RT_H

#ifdef PG_TCC
typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef short int16_t;
typedef unsigned int uint32_t;
typedef int int32_t;
typedef _Bool bool;
#define NULL ((void*)0)
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

#define FC 0x01
#define FZ 0x02
#define FI 0x04
#define FD 0x08
#define FB 0x10
#define FU 0x20
#define FV 0x40
#define FN 0x80

typedef struct m6502 m6502;
struct m6502 {
  uint8_t (*read_byte)(void*, uint16_t);
  void (*write_byte)(void*, uint16_t, uint8_t);
  void* userdata;

  unsigned long cyc;  // CPU cycles

  uint16_t pc;
  uint8_t a, x, y, s, p;
  uint8_t nmi_pending, irq_line, jammed;
  uint8_t decimal;  // 1: ADC/SBC honour the D flag (NMOS 6502/6510); 0: NES 2A03
};

// Base cycles per opcode (official opcodes; unofficial ones as on NMOS parts).
static const uint8_t m6502_cycles[256] = {
    7, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 4, 4, 6, 6,  // 00
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 10
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 4, 4, 6, 6,  // 20
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 30
    6, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 3, 4, 6, 6,  // 40
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 50
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 5, 4, 6, 6,  // 60
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 70
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4,  // 80
    2, 6, 2, 6, 4, 4, 4, 4, 2, 5, 2, 5, 5, 5, 5, 5,  // 90
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4,  // A0
    2, 5, 2, 5, 4, 4, 4, 4, 2, 4, 2, 4, 4, 4, 4, 4,  // B0
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6,  // C0
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // D0
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6,  // E0
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // F0
};

static inline uint8_t rb(m6502* const z, uint16_t addr) { return z->read_byte(z->userdata, addr); }
static inline void wb(m6502* const z, uint16_t addr, uint8_t v) { z->write_byte(z->userdata, addr, v); }
static inline uint8_t nextb(m6502* const z) { return rb(z, z->pc++); }
static inline uint16_t nextw(m6502* const z) {
  uint16_t lo = nextb(z);
  return (uint16_t)(lo | (nextb(z) << 8));
}

static inline void push(m6502* const z, uint8_t v) { wb(z, (uint16_t)(0x100 | z->s), v); z->s--; }
static inline uint8_t pop(m6502* const z) { z->s++; return rb(z, (uint16_t)(0x100 | z->s)); }
static inline void push16(m6502* const z, uint16_t v) { push(z, (uint8_t)(v >> 8)); push(z, (uint8_t)v); }
static inline uint16_t pop16(m6502* const z) { uint16_t lo = pop(z); return (uint16_t)(lo | (pop(z) << 8)); }

static inline void nz(m6502* const z, uint8_t v) {
  z->p = (uint8_t)((z->p & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ));
}

// ---- addressing: each returns the effective address; operand bytes are
// passed in so recompiled code can bake them in as constants. The *_r forms
// add the extra cycle a read takes when indexing crosses a page.
static inline uint16_t am_zpx(m6502* const z, uint8_t b) { return (uint8_t)(b + z->x); }
static inline uint16_t am_zpy(m6502* const z, uint8_t b) { return (uint8_t)(b + z->y); }
static inline uint16_t am_absx(m6502* const z, uint16_t b) { return (uint16_t)(b + z->x); }
static inline uint16_t am_absy(m6502* const z, uint16_t b) { return (uint16_t)(b + z->y); }
static inline uint16_t am_absx_r(m6502* const z, uint16_t b) {
  uint16_t a = (uint16_t)(b + z->x);
  if ((a ^ b) & 0xFF00) z->cyc++;
  return a;
}
static inline uint16_t am_absy_r(m6502* const z, uint16_t b) {
  uint16_t a = (uint16_t)(b + z->y);
  if ((a ^ b) & 0xFF00) z->cyc++;
  return a;
}
static inline uint16_t am_indx(m6502* const z, uint8_t b) {
  uint8_t p = (uint8_t)(b + z->x);
  return (uint16_t)(rb(z, p) | (rb(z, (uint8_t)(p + 1)) << 8));
}
static inline uint16_t am_indy(m6502* const z, uint8_t b) {
  uint16_t base = (uint16_t)(rb(z, b) | (rb(z, (uint8_t)(b + 1)) << 8));
  return (uint16_t)(base + z->y);
}
static inline uint16_t am_indy_r(m6502* const z, uint8_t b) {
  uint16_t base = (uint16_t)(rb(z, b) | (rb(z, (uint8_t)(b + 1)) << 8));
  uint16_t a = (uint16_t)(base + z->y);
  if ((a ^ base) & 0xFF00) z->cyc++;
  return a;
}

// ---- operations
static inline void op_adc_dec(m6502* const z, uint8_t v) {
  unsigned c = z->p & FC, a = z->a;
  unsigned al = (a & 0x0F) + (v & 0x0F) + c;
  if (al > 9) al += 6;
  unsigned ah = (a >> 4) + (v >> 4) + (al > 0x0F);
  uint8_t f = (uint8_t)(z->p & ~(FC | FZ | FN | FV));
  if (((a + v + c) & 0xFF) == 0) f |= FZ;
  if (ah & 8) f |= FN;
  if ((((ah << 4) ^ a) & 0x80) && !((a ^ v) & 0x80)) f |= FV;
  if (ah > 9) ah += 6;
  if (ah > 0x0F) f |= FC;
  z->p = f;
  z->a = (uint8_t)((ah << 4) | (al & 0x0F));
}
static inline void op_sbc_dec(m6502* const z, uint8_t v) {
  unsigned c = z->p & FC, a = z->a;
  unsigned bin = a - v - (1 - c);
  uint8_t r = (uint8_t)bin;
  uint8_t f = (uint8_t)(z->p & ~(FC | FZ | FN | FV));
  if (bin < 0x100) f |= FC;
  if (!r) f |= FZ;
  if (r & 0x80) f |= FN;
  if (((a ^ v) & (a ^ r)) & 0x80) f |= FV;
  int al = (int)(a & 0x0F) - (int)(v & 0x0F) - (int)(1 - c);
  int ah = (int)(a >> 4) - (int)(v >> 4);
  if (al & 0x10) { al -= 6; ah--; }
  if (ah & 0x10) ah -= 6;
  z->p = f;
  z->a = (uint8_t)((ah << 4) | (al & 0x0F));
}
static inline void op_adc(m6502* const z, uint8_t v) {
  if ((z->p & FD) && z->decimal) { op_adc_dec(z, v); return; }
  unsigned sum = (unsigned)z->a + v + (z->p & FC);
  uint8_t r = (uint8_t)sum;
  z->p = (uint8_t)((z->p & ~(FC | FV)) | (sum > 0xFF ? FC : 0) | ((~(z->a ^ v) & (z->a ^ r) & 0x80) ? FV : 0));
  z->a = r;
  nz(z, r);
}
static inline void op_sbc(m6502* const z, uint8_t v) {
  if ((z->p & FD) && z->decimal) { op_sbc_dec(z, v); return; }
  op_adc(z, (uint8_t)~v);
}
static inline void op_cmp(m6502* const z, uint8_t reg, uint8_t v) {
  uint8_t r = (uint8_t)(reg - v);
  z->p = (uint8_t)((z->p & ~FC) | (reg >= v ? FC : 0));
  nz(z, r);
}
static inline void op_and(m6502* const z, uint8_t v) { z->a &= v; nz(z, z->a); }
static inline void op_ora(m6502* const z, uint8_t v) { z->a |= v; nz(z, z->a); }
static inline void op_eor(m6502* const z, uint8_t v) { z->a ^= v; nz(z, z->a); }
static inline void op_bit(m6502* const z, uint8_t v) {
  z->p = (uint8_t)((z->p & ~(FN | FV | FZ)) | (v & (FN | FV)) | ((z->a & v) ? 0 : FZ));
}
static inline uint8_t op_asl(m6502* const z, uint8_t v) {
  z->p = (uint8_t)((z->p & ~FC) | (v >> 7));
  v = (uint8_t)(v << 1);
  nz(z, v);
  return v;
}
static inline uint8_t op_lsr(m6502* const z, uint8_t v) {
  z->p = (uint8_t)((z->p & ~FC) | (v & 1));
  v >>= 1;
  nz(z, v);
  return v;
}
static inline uint8_t op_rol(m6502* const z, uint8_t v) {
  uint8_t c = z->p & FC;
  z->p = (uint8_t)((z->p & ~FC) | (v >> 7));
  v = (uint8_t)((v << 1) | c);
  nz(z, v);
  return v;
}
static inline uint8_t op_ror(m6502* const z, uint8_t v) {
  uint8_t c = z->p & FC;
  z->p = (uint8_t)((z->p & ~FC) | (v & 1));
  v = (uint8_t)((v >> 1) | (c << 7));
  nz(z, v);
  return v;
}
static inline uint8_t op_inc(m6502* const z, uint8_t v) { v++; nz(z, v); return v; }
static inline uint8_t op_dec(m6502* const z, uint8_t v) { v--; nz(z, v); return v; }

// Read-modify-write on memory: real parts write the old value back first.
#define RMW(z, addr, fn) do { uint16_t ad_ = (addr); uint8_t v_ = rb(z, ad_); wb(z, ad_, v_); wb(z, ad_, fn(z, v_)); } while (0)

static inline void branch(m6502* const z, bool cond, int8_t d) {
  if (cond) {
    uint16_t t = (uint16_t)(z->pc + d);
    z->cyc += ((t ^ z->pc) & 0xFF00) ? 2 : 1;
    z->pc = t;
  }
}

static inline void op_php(m6502* const z) { push(z, (uint8_t)(z->p | FB | FU)); }
static inline void op_plp(m6502* const z) { z->p = (uint8_t)((pop(z) & ~FB) | FU); }
static inline void op_rti(m6502* const z) {
  op_plp(z);
  z->pc = pop16(z);
}
static inline void op_brk(m6502* const z) {
  z->pc++;
  push16(z, z->pc);
  push(z, (uint8_t)(z->p | FB | FU));
  z->p |= FI;
  z->pc = (uint16_t)(rb(z, 0xFFFE) | (rb(z, 0xFFFF) << 8));
}
static inline void op_jmp_ind(m6502* const z, uint16_t ptr) {
  // the page-wrap bug: the high byte comes from the same page
  z->pc = (uint16_t)(rb(z, ptr) | (rb(z, (uint16_t)((ptr & 0xFF00) | ((ptr + 1) & 0xFF))) << 8));
}

#endif  // PG_M6502RT_H
