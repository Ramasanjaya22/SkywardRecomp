/* Game-free check of the motion mapping (runtime/motion.h, SKY-64): swing direction from gyro degrees per second,
 * the 8 directions as stick values, and the resting bias. No SDL, no game files. */
#include <assert.h>
#include <stdio.h>

#include "../runtime/motion.h"

int main(void) {
    const double th = 150.0;
    // Below the threshold, or only noise: no swing.
    assert(motion_swing_dir(0, 0, th) == MOTION_NONE);
    assert(motion_swing_dir(100, -100, th) == MOTION_NONE);

    // Yaw swings sideways, pitch up/down; the dominant axis wins, both alike is a diagonal.
    assert(motion_swing_dir(10, 200, th) == MOTION_RIGHT);
    assert(motion_swing_dir(10, -200, th) == MOTION_LEFT);
    assert(motion_swing_dir(200, 10, th) == MOTION_UP);
    assert(motion_swing_dir(-200, 10, th) == MOTION_DOWN);
    assert(motion_swing_dir(200, 200, th) == MOTION_UP_RIGHT);
    assert(motion_swing_dir(200, -200, th) == MOTION_UP_LEFT);  // (pitch up, yaw left)

    // The same sectors as the mouse flick: tan(22.5 deg) = 0.4142 splits cardinal from diagonal.
    assert(motion_swing_dir(60, 160, th) == MOTION_RIGHT);   // (60 <= 0.4142 * 160)
    assert(motion_swing_dir(90, 160, th) == MOTION_UP_RIGHT);

    // Stick values: full for the cardinals, 32767/sqrt(2) for the diagonals.
    {
        int32_t x, y;
        motion_dir_vec(MOTION_UP, &x, &y);
        assert(x == 0 && y == 32767);
        motion_dir_vec(MOTION_RIGHT, &x, &y);
        assert(x == 32767 && y == 0);
        motion_dir_vec(MOTION_DOWN_LEFT, &x, &y);
        assert(x == -23170 && y == -23170);
        motion_dir_vec(MOTION_NONE, &x, &y);
        assert(x == 0 && y == 0);
    }

    // The resting bias is the samples' mean; no samples is no bias.
    {
        float s[9] = {0.1f, 0.2f, 0.3f, 0.1f, 0.2f, 0.3f, 0.1f, 0.2f, 0.3f};
        float b[3];
        motion_bias(s, 3, b);
        assert(fabsf(b[0] - 0.1f) < 1e-5f && fabsf(b[1] - 0.2f) < 1e-5f && fabsf(b[2] - 0.3f) < 1e-5f);
        motion_bias(NULL, 0, b);
        assert(b[0] == 0 && b[1] == 0 && b[2] == 0);
    }

    puts("motion mapping: ok");
    return 0;
}
