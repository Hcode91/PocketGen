// See ym2151.h.
#include "ym2151.h"

#include "../third_party/ymfm/ymfm_opm.h"

namespace {
struct host : ymfm::ymfm_interface {
    int64_t timer[2] = {-1, -1};
    bool irq = false;
    void ymfm_set_timer(uint32_t tnum, int32_t clocks) override { timer[tnum] = clocks; }
    void ymfm_update_irq(bool asserted) override { irq = asserted; }
    void expire(uint32_t t) { m_engine->engine_timer_expired(t); }
};
}  // namespace

struct pg_ym2151 {
    host intf;
    ymfm::ym2151 chip{intf};
};

extern "C" {
pg_ym2151 *pg_ym2151_create(void) { return new (std::nothrow) pg_ym2151(); }
void pg_ym2151_destroy(pg_ym2151 *y) { delete y; }
void pg_ym2151_reset(pg_ym2151 *y) {
    y->intf.timer[0] = y->intf.timer[1] = -1;
    y->intf.irq = false;
    y->chip.reset();
}
void pg_ym2151_write(pg_ym2151 *y, int offset, uint8_t v) { y->chip.write((uint32_t)offset & 1, v); }
uint8_t pg_ym2151_read(pg_ym2151 *y, int offset) { return y->chip.read((uint32_t)offset & 1); }
void pg_ym2151_clock(pg_ym2151 *y, uint32_t clocks) {
    for (int t = 0; t < 2; t++) {
        int64_t left = clocks;
        // a timer may fire several times in one step; expiring re-arms it
        while (y->intf.timer[t] >= 0 && left > 0) {
            if (y->intf.timer[t] > left) { y->intf.timer[t] -= left; break; }
            left -= y->intf.timer[t];
            y->intf.timer[t] = -1;
            y->intf.expire((uint32_t)t);
            if (y->intf.timer[t] <= 0) break;  // not re-armed (or zero length)
        }
    }
}
int pg_ym2151_irq(pg_ym2151 *y) { return y->intf.irq ? 1 : 0; }
void pg_ym2151_generate(pg_ym2151 *y, int32_t *l, int32_t *r) {
    ymfm::ym2151::output_data out;
    y->chip.generate(&out);
    *l = out.data[0];
    *r = out.data[1];
}
}
