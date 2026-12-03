// MSM5205. See msm5205.h for provenance.
#include "msm5205.h"

#include <math.h>
#include <string.h>

static const int index_shift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

void pg_msm5205_init(pg_msm5205 *m) {
    static const int nbl2bit[16][4] = {
        {1, 0, 0, 0}, {1, 0, 0, 1}, {1, 0, 1, 0}, {1, 0, 1, 1},
        {1, 1, 0, 0}, {1, 1, 0, 1}, {1, 1, 1, 0}, {1, 1, 1, 1},
        {-1, 0, 0, 0}, {-1, 0, 0, 1}, {-1, 0, 1, 0}, {-1, 0, 1, 1},
        {-1, 1, 0, 0}, {-1, 1, 0, 1}, {-1, 1, 1, 0}, {-1, 1, 1, 1},
    };
    memset(m, 0, sizeof *m);
    for (int step = 0; step <= 48; step++) {
        int stepval = (int)floor(16.0 * pow(11.0 / 10.0, (double)step));
        for (int nib = 0; nib < 16; nib++) {
            m->diff_lookup[step * 16 + nib] =
                nbl2bit[nib][0] * (stepval * nbl2bit[nib][1] + stepval / 2 * nbl2bit[nib][2] +
                                   stepval / 4 * nbl2bit[nib][3] + stepval / 8);
        }
    }
}

void pg_msm5205_update(pg_msm5205 *m) {
    if (m->reset) {
        m->signal = 0;
        m->step = 0;
        return;
    }
    int val = m->data;
    int s = m->signal + m->diff_lookup[m->step * 16 + (val & 15)];
    if (s > 2047) s = 2047;
    else if (s < -2048) s = -2048;
    m->signal = s;
    m->step += index_shift[val & 7];
    if (m->step > 48) m->step = 48;
    else if (m->step < 0) m->step = 0;
}

float pg_msm5205_output(const pg_msm5205 *m) {
    // 10-bit DAC: the low two bits of the 12-bit signal are dropped.
    return (float)(m->signal & ~3) / 4096.0f;
}
