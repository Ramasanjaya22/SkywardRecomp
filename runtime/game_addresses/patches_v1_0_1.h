// SS 1.0.1's tables: patch sites and targets used by tools/patches.py and the runtime. Only SS's own sites; a new name is added only with the feature that uses it.
// Keep values literal hex: tools/game_addresses.py reads this same file. Every game version has the same names.
// These are guest addresses, not host pointers. Object field offsets remain with their structures.
// An X-macro list (no include guard): included with GA_ADDR(name, value) defined (runtime/game_addresses.h).

// SS: the frame controller's 10-frame average (fdiv s0, s0, s1) and the timestep it stores (frame rate setting)
GA_ADDR(FRAME_CTRL_INTERVAL_SITE,         0x700104a498)
GA_ADDR(FRAME_TIMESTEP,                   0x700181bd38)
// SS: the g3d scene gather's culling frustum loads the camera's 16:9 aspect (ldr s10, [x8, #0x1c4])
GA_ADDR(G3D_CULL_ASPECT_SITE,             0x7000e28ee0)
// SS: the camera's own culling frustum (actors, doors) divides the viewport width by its height (fdiv s10, s1, s2)
GA_ADDR(ACTOR_CULL_ASPECT_SITE,           0x7000b66384)

// SS HD cheat code sites (runtime/ui/cheats.mm, Issue #23): the community Switch sites whose instruction words are
// verified in both builds (tools/patches.py asserts the word at generation time).
GA_ADDR(SS_INVINCIBLE_SITE,               0x7000ae3e58)
GA_ADDR(SS_MOVE_SPEED_SITE,               0x7000a56fe4)
GA_ADDR(SS_RUN_SPEED_SITE,                0x7000a7346c)
GA_ADDR(SS_BEETLE_TIME_SITE,              0x7000279ce4)
GA_ADDR(SS_HIT_RANGE_SITE,                0x7000ace138)
GA_ADDR(SS_GAME_SPEED_SITE,               0x700104a4e8)
// SS: the actor notify walk's listener load (ldp x0, x1, [x21, #0x10]); its loop body is patched in
// tools/patches.py (issue #56: a null listener entry crashed the walk on the entering-Bazaar scene change)
GA_ADDR(NOTIFY_NULL_LISTENER_SITE,        0x7000b11448)
