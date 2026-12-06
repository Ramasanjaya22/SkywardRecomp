// Headless test: a fragment shader the translator cannot translate (issue #41) must come back as a failed ShaderInfo
// (msl NULL, error set), never fault. Covers a missing stage (NULL blob), a truncated blob, and an untracked bindless
// TEX.B (the "FS translate failed: bindless tex (untracked)" case from the Linux crash log).
//
// Build: clang -std=gnu11 -Wall -Wextra -Iruntime tools/test_fs_translate_fail.c runtime/nvn/maxwell/translate.c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nvn/maxwell/shader.h"

static int failures;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static void expect_failed(const char *name, ShaderInfo *si, const char *needle) {
    CHECK(si != NULL, "%s: no ShaderInfo", name);
    if (!si) return;
    CHECK(si->msl == NULL, "%s: msl not NULL", name);
    CHECK(si->error[0] != 0, "%s: error not set", name);
    CHECK(needle == NULL || strstr(si->error, needle) != NULL, "%s: error '%s' lacks '%s'", name, si->error, needle ? needle : "");
    CHECK(si->ntex == 0, "%s: ntex %d on failed shader", name, si->ntex);
    maxwell_free(si);
}

int main(void) {
    ShaderKey key;
    memset(&key, 0, sizeof key);
    key.glsl = 1;

    // 1. the game never bound a fragment stage: no code at all
    expect_failed("null blob", maxwell_translate(NULL, 0x10000, STAGE_FRAGMENT, &key), "no shader code");

    // 2. a blob shorter than the 0x80-byte header plus one instruction
    uint8_t small[0x40] = {0};
    expect_failed("truncated blob", maxwell_translate(small, sizeof small, STAGE_FRAGMENT, &key), "no shader code");

    // 3. untracked bindless TEX.B: header zeroed, code = scheduling word, then a TEX.B whose handle nothing loaded
    uint8_t blob[0xC0] = {0};
    uint64_t tex_b = 0xdeb8000000000000ull;  // TEX.B (same opcode mask as translate.c's BINDLESS_LOG check)
    memcpy(blob + 0x80 + 8, &tex_b, sizeof tex_b);
    expect_failed("untracked bindless tex", maxwell_translate(blob, sizeof blob, STAGE_FRAGMENT, &key), "bindless tex (untracked)");

    // 4. control: a minimal-size blob passes the guard (its translation result is not checked here)
    uint8_t minimal[0x88] = {0};
    ShaderInfo *ok = maxwell_translate(minimal, sizeof minimal, STAGE_FRAGMENT, &key);
    CHECK(ok != NULL, "minimal blob: no ShaderInfo");
    if (ok) {
        CHECK(strstr(ok->error, "no shader code") == NULL, "minimal blob rejected by the size guard");
        maxwell_free(ok);
    }

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("test_fs_translate_fail: all cases passed\n");
    return 0;
}
