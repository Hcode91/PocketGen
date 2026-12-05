// See ym2612.h.
#include "ym2612.h"

#include "../third_party/ymfm/ymfm_opn.h"

namespace {
struct host : ymfm::ymfm_interface {
    int64_t timer[2] = {-1, -1};
    void ymfm_set_timer(uint32_t tnum, int32_t clocks) override { timer[tnum] = clocks; }
    void expire(uint32_t t) { m_engine->engine_timer_expired(t); }
};
}  // namespace

struct pg_ym2612 {
    host intf;
    ymfm::ym2612 chip{intf};
};

extern "C" {
pg_ym2612 *pg_ym2612_create(void) { return new (std::nothrow) pg_ym2612(); }
void pg_ym2612_destroy(pg_ym2612 *y) { delete y; }
void pg_ym2612_reset(pg_ym2612 *y) {
    y->intf.timer[0] = y->intf.timer[1] = -1;
    y->chip.reset();
}
void pg_ym2612_write(pg_ym2612 *y, int offset, uint8_t v) { y->chip.write((uint32_t)offset & 3, v); }
uint8_t pg_ym2612_read(pg_ym2612 *y, int offset) { return y->chip.read((uint32_t)offset & 3); }
void pg_ym2612_clock(pg_ym2612 *y, uint32_t clocks) {
    for (int t = 0; t < 2; t++) {
        int64_t left = clocks;
        while (y->intf.timer[t] >= 0 && left > 0) {
            if (y->intf.timer[t] > left) { y->intf.timer[t] -= left; break; }
            left -= y->intf.timer[t];
            y->intf.timer[t] = -1;
            y->intf.expire((uint32_t)t);
            if (y->intf.timer[t] <= 0) break;
        }
    }
}
void pg_ym2612_generate(pg_ym2612 *y, int32_t *l, int32_t *r) {
    ymfm::ym2612::output_data out;
    y->chip.generate(&out);
    *l = out.data[0];
    *r = out.data[1];
}
}
