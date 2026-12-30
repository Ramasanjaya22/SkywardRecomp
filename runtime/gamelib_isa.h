// The id a game code library must have on this machine: gamelib_full_id, with "-A1" at the end for the AVX1 baseline
// (settings.h GAME_ISA_V2). Without it, code built for AVX2 still counted as current after the player chose AVX1, and
// crashed on an illegal instruction (issue #123). Not in gamelib.h: that header is part of GAMELIB_ID, so an edit there
// makes every player build the game code again; AVX2 libraries keep the id they have. The Makefile adds the same suffix.
#pragma once
#include "gamelib.h"

#define GAMELIB_AVX1_SUFFIX "-A1"

static inline bool gamelib_isa_id(const char *game_dir, bool avx1, char *out, size_t size) {
    if (!gamelib_full_id(game_dir, out, size)) return false;
    size_t n = strlen(out);
    if (avx1 && n < size) snprintf(out + n, size - n, "%s", GAMELIB_AVX1_SUFFIX);
    return true;
}

#ifdef __cplusplus
extern "C" {
#endif
// The same for the baseline in effect (gamelib.c). ARM64 has no baselines: the plain id.
bool gamelib_wanted_id(const char *game_dir, char *out, size_t size);
#ifdef __cplusplus
}
#endif
