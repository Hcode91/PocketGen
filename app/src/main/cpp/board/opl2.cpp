// See opl2.h.
#include "opl2.h"

#include <new>

#include "../third_party/ymfm/ymfm_opl.h"

namespace {
struct host : ymfm::ymfm_interface {
    int64_t timer[2] = {-1, -1};
    void ymfm_set_timer(uint32_t tnum, int32_t clocks) override { timer[tnum] = clocks; }
    void expire(uint32_t t) { m_engine->engine_timer_expired(t); }
};
}  // namespace

struct pg_opl2 {
    host intf;
    ymfm::ym3812 chip{intf};
};

extern "C" {
pg_opl2 *pg_opl2_create(void) { return new (std::nothrow) pg_opl2(); }
void pg_opl2_destroy(pg_opl2 *o) { delete o; }
void pg_opl2_reset(pg_opl2 *o) {
    o->intf.timer[0] = o->intf.timer[1] = -1;
    o->chip.reset();
}
void pg_opl2_write(pg_opl2 *o, int offset, uint8_t v) { o->chip.write((uint32_t)offset & 1, v); }
uint8_t pg_opl2_read(pg_opl2 *o, int offset) { return o->chip.read((uint32_t)offset & 1); }
int32_t pg_opl2_step(pg_opl2 *o) {
    for (int t = 0; t < 2; t++) {
        int64_t left = 72;
        while (o->intf.timer[t] >= 0 && left > 0) {
            if (o->intf.timer[t] > left) { o->intf.timer[t] -= left; break; }
            left -= o->intf.timer[t];
            o->intf.timer[t] = -1;
            o->intf.expire((uint32_t)t);
            if (o->intf.timer[t] <= 0) break;
        }
    }
    ymfm::ym3812::output_data out;
    o->chip.generate(&out);
    return out.data[0];
}
}
