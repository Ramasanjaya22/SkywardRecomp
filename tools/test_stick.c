/* Game-free check of the stick deadzone (runtime/stick.h, issue #25): calibrated centre, radial deadzone, rescale past
 * it and the axis range cap. No game files, no SDL. */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../runtime/stick.h"

int main(void) {
    int32_t x, y;
    // No deadzone: the centre is subtracted and the raw value passes through.
    x = 100, y = 50;
    stick_deadzone(&x, &y, 100, 50, 0);
    assert(x == 0 && y == 0);
    x = 1234, y = -567;
    stick_deadzone(&x, &y, 0, 0, 0);
    assert(x == 1234 && y == -567);

    // Inside the radial deadzone (10% = 3276.7): nothing.
    x = 1000, y = 0;
    stick_deadzone(&x, &y, 0, 0, 10);
    assert(x == 0 && y == 0);
    x = 0, y = -3000;
    stick_deadzone(&x, &y, 0, 0, 10);  // radial: both axes count
    assert(x == 0 && y == 0);

    // Past it: rescaled linearly, direction kept, full range reached at the edge.
    x = 10000, y = 0;
    stick_deadzone(&x, &y, 0, 0, 10);
    assert(llabs((long long)x - 6723) <= 1 && y == 0);  // (10000 - 3276.7) / 32767 * 32767
    x = 5000, y = 5000;
    stick_deadzone(&x, &y, 0, 0, 10);
    {
        double m = sqrt((double)x * x + (double)y * y);
        assert(fabs(m - (7071.07 - 3276.7)) < 2.0);
        assert(x == y);  // 45 degrees stays 45 degrees
    }

    // The calibrated centre is subtracted before the deadzone.
    x = 18000, y = 2000;
    stick_deadzone(&x, &y, 12000, 2000, 10);  // (6000 after the centre: past the 3276.7 deadzone)
    assert(x > 0 && y == 0);

    // Nothing leaves the axis range, even with a centre at the opposite edge (the rescale to 32767 is the range's edge).
    x = 32767, y = 32767;
    stick_deadzone(&x, &y, -32767, -32767, 40);
    assert(x > 0 && x == y && x <= 32767);

    puts("stick deadzone: ok");
    return 0;
}
