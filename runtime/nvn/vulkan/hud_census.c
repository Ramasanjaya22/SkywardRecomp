// HUD/scene boundary census: the pure classifier (see hud_census.h). No Vulkan, no game files.
#include "hud_census.h"

#include <string.h>

static uint64_t mix(uint64_t h, uint64_t x) {
    h ^= x;
    h *= 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
    return h;
}

uint64_t hud_census_pipeline_key(uint64_t vs, uint64_t fs) {
    return mix(mix(0x243F6A8885A308D3ull, vs), fs);
}

void hud_census_history_reset(HudCensusHistory *h) {
    if (h) memset(h, 0, sizeof *h);
}

bool hud_census_history_add(HudCensusHistory *h, const uint64_t *keys, int nkeys, int ndraws) {
    if (!h || h->frames >= HUD_CENSUS_FRAMES) return false;
    int n = ndraws < 0 ? 0 : ndraws;
    int avail = nkeys < 0 ? 0 : nkeys;
    int m = avail < HUD_CENSUS_MAX_DRAWS ? avail : HUD_CENSUS_MAX_DRAWS;
    if (m > n) m = n;  // (a tail can never hold more draws than the frame had)
    h->ndraws[h->frames] = n;
    for (int i = 0; i < m; i++) h->keys[h->frames][HUD_CENSUS_MAX_DRAWS - m + i] = keys[avail - m + i];
    h->frames++;
    return h->frames < HUD_CENSUS_FRAMES;
}

HudCensusVerdict hud_census_classify(const HudCensusHistory *h) {
    HudCensusVerdict v = {0};
    if (!h || h->frames == 0) {
        v.why = "no frames recorded (no draw after a world draw before a present)";
        return v;
    }
    v.frames = h->frames;
    if (h->frames < HUD_CENSUS_FRAMES) {
        v.why = "fewer than 60 frames recorded";
        return v;
    }
    v.decided = true;
    int max_tail = HUD_CENSUS_MAX_DRAWS;
    for (int f = 0; f < h->frames; f++) {
        int n = h->ndraws[f] < HUD_CENSUS_MAX_DRAWS ? (h->ndraws[f] < 0 ? 0 : h->ndraws[f]) : HUD_CENSUS_MAX_DRAWS;
        if (n < max_tail) max_tail = n;
    }
    if (max_tail <= 0) {
        v.why = "a frame had no draw between its last world draw and the present";
        return v;
    }
    // The candidate boundary is the longest suffix whose keys, draw for draw from the end, are the same in every frame.
    int L = 0;
    for (; L < max_tail; L++) {
        uint64_t k = h->keys[0][HUD_CENSUS_MAX_DRAWS - 1 - L];
        bool same = true;
        for (int f = 1; f < h->frames; f++)
            if (h->keys[f][HUD_CENSUS_MAX_DRAWS - 1 - L] != k) {
                same = false;
                break;
            }
        if (!same) break;
    }
    v.tail_len = L;
    if (L == 0) {
        v.why = "the draw at the same distance from the end has a different pipeline key in each frame";
        return v;
    }
    v.separable = true;
    v.family = h->keys[0][HUD_CENSUS_MAX_DRAWS - 1];
    v.why = "the same pipeline-key sequence ends all 60 frames";
    return v;
}
