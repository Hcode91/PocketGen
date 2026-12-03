// Reference side of the differential test: the unmodified superzazu/z80 core.
#include "env.h"
#include "z80.h"  // pristine reference header (include path points at it)

static uint8_t o_in(z80 *z, uint8_t port) { return env_in((env *)z->userdata, port); }
static void o_out(z80 *z, uint8_t port, uint8_t v) { env_out((env *)z->userdata, port, v); }

static void set_f(z80 *z, uint8_t v) {
    z->cf = v & 1; z->nf = (v >> 1) & 1; z->pf = (v >> 2) & 1; z->xf = (v >> 3) & 1;
    z->hf = (v >> 4) & 1; z->yf = (v >> 5) & 1; z->zf = (v >> 6) & 1; z->sf = (v >> 7) & 1;
}
static uint8_t get_f(z80 *z) {
    return (uint8_t)(z->cf | z->nf << 1 | z->pf << 2 | z->xf << 3 | z->hf << 4 | z->yf << 5 |
                     z->zf << 6 | z->sf << 7);
}

void oracle_run(ts_state *s, env *e, unsigned long until) {
    z80 z;
    z80_init(&z);
    z.read_byte = env_read;
    z.write_byte = env_write;
    z.port_in = o_in;
    z.port_out = o_out;
    z.userdata = e;
    z.pc = s->pc; z.sp = s->sp; z.ix = s->ix; z.iy = s->iy; z.mem_ptr = s->wz;
    z.a = s->a; set_f(&z, s->f); z.b = s->b; z.c = s->c; z.d = s->d; z.e = s->e; z.h = s->h; z.l = s->l;
    z.a_ = s->a_; z.f_ = s->f_; z.b_ = s->b_; z.c_ = s->c_; z.d_ = s->d_; z.e_ = s->e_; z.h_ = s->h_; z.l_ = s->l_;
    z.i = s->i; z.r = s->r; z.iff1 = s->iff1; z.iff2 = s->iff2; z.interrupt_mode = s->im;
    z.halted = s->halted; z.iff_delay = s->iff_delay; z.cyc = s->cyc;
    while (z.cyc < until) z80_step(&z);
    s->pc = z.pc; s->sp = z.sp; s->ix = z.ix; s->iy = z.iy; s->wz = z.mem_ptr;
    s->a = z.a; s->f = get_f(&z); s->b = z.b; s->c = z.c; s->d = z.d; s->e = z.e; s->h = z.h; s->l = z.l;
    s->a_ = z.a_; s->f_ = z.f_; s->b_ = z.b_; s->c_ = z.c_; s->d_ = z.d_; s->e_ = z.e_; s->h_ = z.h_; s->l_ = z.l_;
    s->i = z.i; s->r = z.r; s->iff1 = z.iff1; s->iff2 = z.iff2; s->im = z.interrupt_mode;
    s->halted = z.halted; s->iff_delay = z.iff_delay; s->cyc = z.cyc;
}
