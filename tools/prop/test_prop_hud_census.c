// Property test (regression of 4a5dee99): hud_census_history_add must never read outside the `nkeys` keys it is
// handed, keep the true draw count, and store the last min(nkeys, MAX, ndraws) keys right-aligned.
// Build with -fsanitize=address: keys are heap-allocated with EXACT size, so one byte past is a hard failure.
// -DPREFIX_API builds against the pre-fix 3-argument signature (caller hands a tail of nkeys but the count ndraws),
// reproducing the original out-of-bounds read; the run must FAIL there and PASS on current code.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvn/vulkan/hud_census.h"

#ifdef PREFIX_API
#define ADD(h, k, nk, nd) hud_census_history_add((h), (k), (nd))
#else
#define ADD(h, k, nk, nd) hud_census_history_add((h), (k), (nk), (nd))
#endif

static uint64_t s = 0x2545F4914F6CDD1Dull;
static uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static long bad;
#define CHK(c, ...) do { if (!(c)) { if (bad++ < 10) { printf("FAIL: " __VA_ARGS__); puts(""); } } } while (0)

int main(void) {
    HudCensusHistory *h = malloc(sizeof *h);
    for (long it = 0; it < 200000; it++) {
        int maxd = HUD_CENSUS_MAX_DRAWS;
        int nkeys = (int)(rnd() % (maxd + 40));                       // may exceed MAX
        int ndraws = (rnd() & 7) == 0 ? -(int)(rnd() % 5) : (int)(rnd() % (maxd * 3));  // incl. negative / > MAX
        if (rnd() & 1) { ndraws = nkeys; }                            // the original consistent case
        if (nkeys > 0 && ndraws > 0 && ndraws < nkeys && (rnd() & 1)) nkeys = ndraws;  // tail never longer than the frame
#ifdef PREFIX_API
        if (nkeys > ndraws) nkeys = ndraws;                           // pre-fix API cannot express nkeys != ndraws
        if (nkeys < 0) nkeys = 0;
        if (nkeys > maxd) nkeys = maxd;                               // exec.c hands over a tail of at most MAX keys
        if (ndraws > maxd && nkeys == 0) nkeys = 1;
#endif
        uint64_t *keys = malloc((size_t)(nkeys > 0 ? nkeys : 1) * sizeof *keys);
        for (int i = 0; i < nkeys; i++) keys[i] = rnd() | 1;
        hud_census_history_reset(h);
        int f = (int)(rnd() % 3);                                     // pre-fill a few frames: index must not matter
        for (int i = 0; i < f; i++) ADD(h, keys, nkeys, ndraws);
        bool more = ADD(h, keys, nkeys, ndraws);
        CHK(h->frames == f + 1 && more == (h->frames < HUD_CENSUS_FRAMES), "frames/return nk=%d nd=%d", nkeys, ndraws);
        int want_n = ndraws < 0 ? 0 : ndraws;
        CHK(h->ndraws[f] == want_n, "ndraws stored %d want %d", h->ndraws[f], want_n);
        int avail = nkeys < 0 ? 0 : nkeys, m = avail < maxd ? avail : maxd;
        if (m > want_n) m = want_n;
        for (int i = 0; i < m; i++)
            CHK(h->keys[f][maxd - m + i] == keys[avail - m + i], "tail misplaced nk=%d nd=%d i=%d", nkeys, ndraws, i);
        for (int i = 0; i < maxd - m; i++)
            CHK(h->keys[f][i] == 0, "stale key before tail nk=%d nd=%d idx=%d", nkeys, ndraws, i);
        free(keys);
    }
    // full window: add must refuse and not change anything
    hud_census_history_reset(h);
    uint64_t k = 7;
    for (int i = 0; i < HUD_CENSUS_FRAMES; i++) ADD(h, &k, 1, 1);
    CHK(h->frames == HUD_CENSUS_FRAMES && ADD(h, &k, 1, 1) == false && h->frames == HUD_CENSUS_FRAMES, "full window");
    free(h);
    printf("failures=%ld\nRESULT: %s\n", bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
