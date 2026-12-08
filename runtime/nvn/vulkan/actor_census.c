// Dynamic-object draw census: the pure classifier (see actor_census.h). No Vulkan, no game files.
#include "actor_census.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

uint64_t actor_census_slot_digest(const void *data, uint64_t size) {
    if (!data || !size) return 0;
    if (size > ACTOR_CENSUS_DIGEST_BYTES) size = ACTOR_CENSUS_DIGEST_BYTES;
    const uint8_t *p = data;
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint64_t i = 0; i < size; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h ? h : 1;  // (0 is "no data")
}

uint32_t actor_census_matrix_rows(const void *data, uint64_t size) {
    if (!data) return 0;
    if (size > ACTOR_CENSUS_ROWS_BYTES) size = ACTOR_CENSUS_ROWS_BYTES;
    uint32_t rows = 0;
    const uint8_t *p = data;
    for (uint64_t o = 0; o + 16 <= size; o += 16) {
        float v[4];
        memcpy(v, p + o, sizeof v);
        if (!isfinite(v[0]) || !isfinite(v[1]) || !isfinite(v[2]) || !isfinite(v[3])) continue;
        if (fabsf(v[0]) > 1e5f || fabsf(v[1]) > 1e5f || fabsf(v[2]) > 1e5f || fabsf(v[3]) > 1e5f) continue;
        rows++;
    }
    return rows;
}

bool actor_census_slot_is_camera(int kind, int index) { return kind == ACTOR_SLOT_CBUF && index == 8; }

void actor_census_family_name(char *out, size_t out_size, uint64_t vs, uint64_t fs) {
    if (!out || !out_size) return;
    snprintf(out, out_size, "vs %016llx fs %016llx", (unsigned long long)vs, (unsigned long long)fs);
}

static int kept(const ActorCensusHistory *h, int f) {
    int n = h->ndraws[f];
    if (n < 0) n = 0;
    return n < ACTOR_CENSUS_MAX_DRAWS ? n : ACTOR_CENSUS_MAX_DRAWS;
}

// The f-th recorded frame's i-th kept draw (frames are right-aligned in their row).
static const ActorDraw *at(const ActorCensusHistory *h, int f, int i) {
    int n = kept(h, f);
    return &h->draws[f][ACTOR_CENSUS_MAX_DRAWS - n + i];
}

static bool same_family(const ActorDraw *d, uint64_t vs, uint64_t fs, uint32_t slot_mask, uint32_t ssbo_mask, uint32_t attr_ints) {
    return d->vs == vs && d->fs == fs && d->slot_mask == slot_mask && d->ssbo_mask == ssbo_mask && d->attr_ints == attr_ints;
}

static const ActorSlot *find_slot(const ActorDraw *d, int kind, int index) {
    for (int i = 0; i < d->nslots && i < ACTOR_CENSUS_MAX_SLOTS; i++)
        if (d->slots[i].kind == kind && d->slots[i].index == index) return &d->slots[i];
    return NULL;
}

void actor_census_history_reset(ActorCensusHistory *h) {
    if (h) memset(h, 0, sizeof *h);
}

bool actor_census_history_add(ActorCensusHistory *h, const ActorDraw *draws, int n) {
    if (!h || h->frames >= ACTOR_CENSUS_FRAMES) return false;
    int m = n < 0 ? 0 : n > ACTOR_CENSUS_MAX_DRAWS ? ACTOR_CENSUS_MAX_DRAWS : n;
    h->ndraws[h->frames] = n < 0 ? 0 : n;
    for (int i = 0; i < m; i++) h->draws[h->frames][ACTOR_CENSUS_MAX_DRAWS - m + i] = draws[n - m + i];
    h->frames++;
    return h->frames < ACTOR_CENSUS_FRAMES;
}

int actor_census_families(const ActorCensusHistory *h, ActorFamily *out, int max) {
    if (!h || !out || max <= 0 || h->frames == 0) return 0;
    // The candidates are the last frame's signatures (a family present in every frame is one of them), most draws first.
    int n = 0, lastf = h->frames - 1, k = kept(h, lastf);
    for (int i = 0; i < k && n < max; i++) {
        const ActorDraw *d = at(h, lastf, i);
        int j = 0;
        for (; j < n; j++)
            if (same_family(d, out[j].vs, out[j].fs, out[j].slot_mask, out[j].ssbo_mask, out[j].attr_ints)) break;
        if (j < n) {
            out[j].draws_last++;
            continue;
        }
        out[n++] = (ActorFamily){d->vs, d->fs, d->slot_mask, d->ssbo_mask, d->attr_ints, 0, 1, 0};
    }
    for (int j = 0; j < n; j++) {
        out[j].frames_present = 0;
        out[j].draws_total = 0;
        for (int f = 0; f < h->frames; f++) {
            int kf = kept(h, f), seen = 0;
            for (int i = 0; i < kf; i++) {
                const ActorDraw *d = at(h, f, i);
                if (!same_family(d, out[j].vs, out[j].fs, out[j].slot_mask, out[j].ssbo_mask, out[j].attr_ints)) continue;
                seen = 1;
                out[j].draws_total++;
            }
            if (seen) out[j].frames_present++;
        }
    }
    for (int a = 0; a < n; a++)  // (insertion sort: the counts are small, and ties keep the first-seen order)
        for (int b = a + 1; b < n; b++)
            if (out[b].draws_last > out[a].draws_last) {
                ActorFamily t = out[a];
                out[a] = out[b];
                out[b] = t;
            }
    return n;
}

ActorCensusVerdict actor_census_classify(const ActorCensusHistory *h) {
    ActorCensusVerdict v = {0};
    v.pose_kind = v.pose_index = -1;
    if (!h || h->frames == 0) {
        snprintf(v.why, sizeof v.why, "no frames recorded (no depth-tested world draw into the presented image before a present)");
        return v;
    }
    v.frames = h->frames;
    if (h->frames < ACTOR_CENSUS_FRAMES) {
        snprintf(v.why, sizeof v.why, "fewer than %d frames recorded (%d)", ACTOR_CENSUS_FRAMES, h->frames);
        return v;
    }
    v.decided = true;
    ActorFamily fam[ACTOR_CENSUS_MAX_FAMILIES];
    int nf = actor_census_families(h, fam, ACTOR_CENSUS_MAX_FAMILIES);
    int best = -1;
    for (int i = 0; i < nf && i < ACTOR_CENSUS_MAX_FAMILIES; i++)
        if (fam[i].frames_present == h->frames && (best < 0 || fam[i].draws_last > fam[best].draws_last)) best = i;
    if (best < 0) {
        snprintf(v.why, sizeof v.why,
                 "no pipeline family recurs in all %d frames (the last frame has %d signature%s): the skinned draws are not "
                 "one stable pipeline, so per-object motion cannot be paired frame to frame; camera only",
                 h->frames, nf, nf == 1 ? "" : "s");
        return v;
    }
    const ActorFamily *b = &fam[best];
    v.vs = b->vs; v.fs = b->fs; v.family_frames = b->frames_present; v.family_draws = b->draws_last;
    // The pose slot: the family's largest non-camera guest buffer with matrix-like rows in its first bytes.
    int kind = -1, index = -1;
    uint32_t size = 0, rows = 0;
    int lastf = h->frames - 1, k = kept(h, lastf);
    for (int i = 0; i < k; i++) {
        const ActorDraw *d = at(h, lastf, i);
        if (!same_family(d, b->vs, b->fs, b->slot_mask, b->ssbo_mask, b->attr_ints)) continue;
        for (int s = 0; s < d->nslots && s < ACTOR_CENSUS_MAX_SLOTS; s++) {
            const ActorSlot *sl = &d->slots[s];
            if (!sl->size || sl->rows < 2 || actor_census_slot_is_camera(sl->kind, sl->index)) continue;
            bool better = size == 0 || sl->size > size ||
                          (sl->size == size && (sl->kind < kind || (sl->kind == kind && sl->index < index)));
            if (better) { kind = sl->kind; index = sl->index; size = sl->size; rows = sl->rows; }
        }
    }
    if (index < 0) {
        char name[ACTOR_CENSUS_NAME];
        actor_census_family_name(name, sizeof name, b->vs, b->fs);
        snprintf(v.why, sizeof v.why,
                 "%s recurs in all %d frames (%d draws in the last) but reads no guest cbuf/sbuf with matrix-like rows: "
                 "no per-object transform is readable from the bound tables; camera only",
                 name, h->frames, b->draws_last);
        return v;
    }
    v.pose_kind = kind; v.pose_index = index; v.pose_size = size; v.pose_rows = rows;
    // Pose evidence, frame by frame: two of the family's draws with different data (per object), and its first draw's
    // data changing from the frame before (animated). Both are what a dlss_actor-style pass re-skins with.
    uint64_t prev_first = 0;
    bool have_prev = false;
    for (int f = 0; f < h->frames; f++) {
        int kf = kept(h, f);
        bool have_first = false, vary = false;
        uint64_t first = 0;
        for (int i = 0; i < kf; i++) {
            const ActorDraw *d = at(h, f, i);
            if (!same_family(d, b->vs, b->fs, b->slot_mask, b->ssbo_mask, b->attr_ints)) continue;
            const ActorSlot *sl = find_slot(d, kind, index);
            if (!sl) continue;
            if (!have_first) { first = sl->digest; have_first = true; }
            else if (sl->digest != first) vary = true;
        }
        if (vary) v.per_draw_frames++;
        if (have_first && have_prev && first != prev_first) v.per_frame_changes++;
        prev_first = first; have_prev = have_first;
    }
    char name[ACTOR_CENSUS_NAME];
    actor_census_family_name(name, sizeof name, b->vs, b->fs);
    v.feasible = v.per_draw_frames > 0 || v.per_frame_changes > 0;
    if (v.feasible)
        snprintf(v.why, sizeof v.why,
                 "%s: %d draws in the last frame, pose slot %c%d (size %u, %u matrix rows); pose data differs between its "
                 "draws in %d frames and between frames in %d - per-object motion vectors are reachable (Longshot's "
                 "dlss_actor re-skins with the draw's own data)",
                 name, b->draws_last, kind == ACTOR_SLOT_SBUF ? 's' : 'c', index, size, rows, v.per_draw_frames,
                 v.per_frame_changes);
    else
        snprintf(v.why, sizeof v.why,
                 "%s: %d draws in the last frame, pose slot %c%d (size %u, %u matrix rows) but its content never changed "
                 "(no per-draw, no per-frame change): the bound data carries no motion; camera only",
                 name, b->draws_last, kind == ACTOR_SLOT_SBUF ? 's' : 'c', index, size, rows);
    return v;
}
