// Checks for the HUD/scene boundary census classifier (no GPU, no game files). tools/test_hud_census.py compiles and
// runs this against runtime/nvn/vulkan/hud_census.c.
#include "nvn/vulkan/hud_census.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                                                        \
            fails++;                                                                                                   \
        }                                                                                                              \
    } while (0)

// One frame: `prefix` draws whose keys the caller varies, then the stable tail. Returns nothing; fills keys/n.
static int frame(uint64_t *keys, int prefix, uint64_t seed, const uint64_t *tail, int ntail) {
    int n = 0;
    for (int i = 0; i < prefix; i++) keys[n++] = seed + (uint64_t)i;
    for (int i = 0; i < ntail; i++) keys[n++] = tail[i];
    return n;
}

int main(void) {
    uint64_t keys[HUD_CENSUS_MAX_DRAWS];
    HudCensusHistory h;

    // (a) No frames at all: NOT-SEPARABLE, with a reason (never a silent pass).
    hud_census_history_reset(&h);
    HudCensusVerdict v = hud_census_classify(&h);
    CHECK(!v.decided);
    CHECK(!v.separable);
    CHECK(v.frames == 0);
    CHECK(v.why && *v.why);
    printf("empty: %s\n", v.why);

    // (b) A stable 3-draw tail in all 60 frames -> SEPARABLE, tail 3, the tail's last key is the family.
    static const uint64_t tail3[3] = {0xA1, 0xB2, 0xC3};
    hud_census_history_reset(&h);
    for (int f = 0; f < HUD_CENSUS_FRAMES; f++) {
        int n = frame(keys, 7, 0x1000 + (uint64_t)f * 16, tail3, 3);
        hud_census_history_add(&h, keys, n);
    }
    v = hud_census_classify(&h);
    CHECK(v.decided);
    CHECK(v.separable);
    CHECK(v.tail_len == 3);
    CHECK(v.family == 0xC3);
    CHECK(v.frames == HUD_CENSUS_FRAMES);
    CHECK(v.why && *v.why);
    printf("stable tail: len %d family %016llx (%s)\n", v.tail_len, (unsigned long long)v.family, v.why);

    // (c) The tail changes every frame -> NOT-SEPARABLE, with a reason.
    hud_census_history_reset(&h);
    for (int f = 0; f < HUD_CENSUS_FRAMES; f++) {
        for (int i = 0; i < 4; i++) keys[i] = 0x2000 + (uint64_t)i;
        keys[4] = 0x9000 + (uint64_t)f;
        hud_census_history_add(&h, keys, 5);
    }
    v = hud_census_classify(&h);
    CHECK(v.decided);
    CHECK(!v.separable);
    CHECK(v.tail_len == 0);
    CHECK(v.why && *v.why);
    printf("changing tail: %s\n", v.why);

    // (d) Fewer than 60 frames: no verdict yet (the census must not guess early).
    hud_census_history_reset(&h);
    for (int f = 0; f < HUD_CENSUS_FRAMES - 1; f++) {
        int n = frame(keys, 7, 0x3000 + (uint64_t)f * 16, tail3, 3);
        hud_census_history_add(&h, keys, n);
    }
    v = hud_census_classify(&h);
    CHECK(!v.decided);
    CHECK(!v.separable);
    CHECK(v.frames == HUD_CENSUS_FRAMES - 1);
    CHECK(v.why && *v.why);
    printf("short window: %s\n", v.why);

    // (e) Counts vary but the 3-draw suffix repeats: still SEPARABLE, boundary found from the end.
    hud_census_history_reset(&h);
    for (int f = 0; f < HUD_CENSUS_FRAMES; f++) {
        int n = frame(keys, 3 + (f % 8), 0x4000 + (uint64_t)f * 32, tail3, 3);
        hud_census_history_add(&h, keys, n);
    }
    v = hud_census_classify(&h);
    CHECK(v.decided);
    CHECK(v.separable);
    CHECK(v.tail_len == 3);
    printf("varying counts: len %d\n", v.tail_len);

    // (f) A frame with no post-world draw: NOT-SEPARABLE, with the reason naming it.
    hud_census_history_reset(&h);
    for (int f = 0; f < HUD_CENSUS_FRAMES; f++) {
        int n = f == 17 ? 0 : frame(keys, 7, 0x5000 + (uint64_t)f * 16, tail3, 3);
        hud_census_history_add(&h, keys, n);
    }
    v = hud_census_classify(&h);
    CHECK(v.decided);
    CHECK(!v.separable);
    CHECK(v.why && strstr(v.why, "no draw"));
    printf("empty frame: %s\n", v.why);

    // (g) The window caps at 60 frames: a 61st add is refused and does not disturb the verdict window.
    hud_census_history_reset(&h);
    bool more = true;
    for (int f = 0; f < HUD_CENSUS_FRAMES; f++) {
        int n = frame(keys, 7, 0x6000 + (uint64_t)f * 16, tail3, 3);
        more = hud_census_history_add(&h, keys, n);
    }
    CHECK(!more);
    keys[0] = 0x7777;
    CHECK(!hud_census_history_add(&h, keys, 1));
    CHECK(h.frames == HUD_CENSUS_FRAMES);

    // (h) The pipeline key is deterministic and separates different shader pairs.
    uint64_t k1 = hud_census_pipeline_key(0x1111, 0x2222), k2 = hud_census_pipeline_key(0x1111, 0x2222);
    uint64_t k3 = hud_census_pipeline_key(0x1111, 0x3333);
    CHECK(k1 == k2);
    CHECK(k1 != k3);

    if (fails) {
        printf("%d check(s) failed\n", fails);
        return 1;
    }
    printf("OK: HUD census classifier\n");
    return 0;
}
