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
// SS: the five walks of an actor's sound list (dAcBase_c::mSoundList): each walk's `csel node, sentinel, head, eq`;
// it and the walk's next load are patched in tools/patches.py (issues #56 #62 #69: a node linked on into a dead
// actor's list crashed the walks on the entering-Bazaar scene change). 1-3: postExecute's calc, 4-5: preDelete's.
GA_ADDR(SOUND_LIST_WALK_1,                0x7000b1143c)
GA_ADDR(SOUND_LIST_WALK_2,                0x7000ddc75c)
GA_ADDR(SOUND_LIST_WALK_3,                0x7000ec66cc)
GA_ADDR(SOUND_LIST_WALK_4,                0x7000ec6378)
GA_ADDR(SOUND_LIST_WALK_5,                0x7000ec63dc)
// SS: the NPC's SoundInfo::initSource loading the node's actor just before it appends the node (`ldr x10, [x19, #0x430]`):
// reports a node that is already linked (issue #69: who linked the fortune teller's node into a second list)
GA_ADDR(NPC_SOUND_INFO_APPEND_SITE,       0x700050d168)
