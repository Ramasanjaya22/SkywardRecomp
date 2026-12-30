/* Game-free check of the stick deadzone (runtime/stick.h, issue #25): calibrated centre, radial deadzone, the rescale
 * to the outer range and the axis range cap. No game files, no SDL. */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../runtime/stick.h"

int main(void) {
    int32_t x, y;
    StickCfg plain = {0, 1.0f, 0, 0};
    StickCfg dz10 = {0.10f, 1.0f, 0, 0};

    // No deadzone: the raw value passes through.
    x = 1234, y = -567;
    stick_apply(&x, &y, plain);
    assert(x == 1234 && y == -567);

    // Inside the radial deadzone (both axes count): nothing.
    x = 1000, y = 0;
    stick_apply(&x, &y, dz10);
    assert(x == 0 && y == 0);
    x = 0, y = -3000;
    stick_apply(&x, &y, dz10);
    assert(x == 0 && y == 0);

    // Just past it: a small output, not a jump to the raw value.
    x = 5000, y = 0;  // 0.1526 > 0.10: about 5.8% of the range, not 15%
    stick_apply(&x, &y, dz10);
    assert(x > 0 && x < 2500 && y == 0);

    // Direction kept, and the edge reaches the full range.
    x = 32767, y = 0;
    stick_apply(&x, &y, dz10);
    assert(x == 32767 && y == 0);
    x = 20000, y = 20000;
    stick_apply(&x, &y, dz10);
    assert(x == y && x > 0);

    // The outer range: a stick that only reaches 80% still gets the full output at 80%.
    StickCfg outer80 = {0.10f, 0.80f, 0, 0};
    x = (int32_t)(0.80 * 32767), y = 0;
    stick_apply(&x, &y, outer80);
    assert(x >= 32766 && y == 0);
    x = (int32_t)(0.50 * 32767), y = 0;  // between the deadzone and it: (0.5 - 0.1) / 0.7 of the range
    stick_apply(&x, &y, outer80);
    assert(x > 18000 && x < 19500);

    // Extreme raw values clamp cleanly (SDL can report -32768).
    x = -32768, y = 0;
    stick_apply(&x, &y, plain);
    assert(x == -32767 && y == 0);
    x = 32767, y = -32768;
    stick_apply(&x, &y, plain);
    assert(x > 0 && y < 0 && abs((int)x) <= 32767 && abs((int)y) <= 32767);

    // The calibrated centre is subtracted before the deadzone.
    StickCfg off = {0.10f, 1.0f, 12000, 2000};
    x = 18000, y = 2000;  // 6000 after the centre: past the 3276.7 deadzone
    stick_apply(&x, &y, off);
    assert(x > 0 && y == 0);

    // The defaults: a stick drifting by 8% rests, a small push walks, 95% of the way is full speed, and the right stick
    // (the sword) ignores a brush the left one takes.
    StickCfg left = {STICK_DZ_LEFT, STICK_OUTER_DEFAULT, 0, 0}, right = {STICK_DZ_RIGHT, STICK_OUTER_DEFAULT, 0, 0};
    x = (int32_t)(0.08 * 32767), y = 0;
    stick_apply(&x, &y, left);
    assert(x == 0 && y == 0);
    x = (int32_t)(0.13 * 32767), y = 0;
    stick_apply(&x, &y, left);
    assert(x > 0 && x < 0.05 * 32767);
    x = (int32_t)(0.13 * 32767), y = 0;
    stick_apply(&x, &y, right);
    assert(x == 0 && y == 0);
    x = (int32_t)(0.951 * 32767), y = 0;
    stick_apply(&x, &y, left);
    assert(x == 32767 && y == 0);

    // Degenerate settings stay finite and bounded (a full diagonal still gives a full-length vector).
    StickCfg degenerate = {0.50f, 0.70f, 0, 0};  // outer is pulled up to inner + 0.05
    x = 32767, y = -32767;
    stick_apply(&x, &y, degenerate);
    assert(x > 0 && y < 0 && x + y == 0 && sqrt((double)x * x + (double)y * y) <= 32767.5);
    StickCfg nan = {NAN, NAN, 0, 0};
    x = 32767, y = 0;
    stick_apply(&x, &y, nan);
    assert(x == 32767 && y == 0);

    // Capture is refused when either stick is held away from rest (0.25 of the range).
    assert(stick_can_capture(8000, 0));
    assert(!stick_can_capture(9000, 0));
    assert(!stick_can_capture(0, -9000));

    puts("stick deadzone: ok");
    return 0;
}
