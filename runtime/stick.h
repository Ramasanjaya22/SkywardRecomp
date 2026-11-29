// Analog stick deadzone (issue #25): the pad's raw axes (SDL units, centre 0) minus a calibrated centre, with a radial
// deadzone and a linear rescale past it, so a drifting stick rests and the full range still reaches 32767. Pure math:
// tools/test_stick.py.
#pragma once
#include <math.h>
#include <stdint.h>

// x, y: raw SDL axes (y as the game takes it: up = +y). cal_*: the stick's resting values, subtracted first (0: as
// the pad reports it). percent: 0..40 of the axis range (0: no deadzone, the default).
static inline void stick_deadzone(int32_t *x, int32_t *y, int32_t cal_x, int32_t cal_y, int percent) {
    double dx = (double)*x - cal_x, dy = (double)*y - cal_y;
    if (percent <= 0) {
        *x = (int32_t)dx, *y = (int32_t)dy;
        return;
    }
    double dz = percent * 327.67;  // (32767 * percent / 100)
    double m = sqrt(dx * dx + dy * dy);
    if (m <= dz) {
        *x = *y = 0;
        return;
    }
    double k = (m - dz) / (m > 32767.0 ? m : 32767.0) * 32767.0 / m;  // (past 32767: never above the range)
    double ox = dx * k, oy = dy * k;
    *x = (int32_t)(ox > 32767 ? 32767 : ox < -32767 ? -32767 : ox);
    *y = (int32_t)(oy > 32767 ? 32767 : oy < -32767 ? -32767 : oy);
}
