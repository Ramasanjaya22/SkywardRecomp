// The NGX crash guard (runtime/nvn/vulkan/dlss_guard.h): no GPU, no NVIDIA files, no game files. argv[1]: a scratch folder.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/nvn/vulkan/dlss_guard.h"

static bool has(const char *dir, const char *name) {
    char line[512];
    return dlss_guard_read(dir, name, line, sizeof line);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *dir = argv[1];
    const char *drv_a = "C:\\Windows\\System32\\DriverStore\\FileRepository\\nvmdi.inf_amd64_aaaa";
    const char *drv_b = "C:\\Windows\\System32\\DriverStore\\FileRepository\\nvmdi.inf_amd64_bbbb";

    // a clean start, an NGX call that returns: nothing is left behind
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CLEAR);
    dlss_guard_enter(dir, drv_a);
    assert(has(dir, DLSS_GUARD_PENDING));  // (written before the call)
    dlss_guard_leave(dir);
    assert(!has(dir, DLSS_GUARD_PENDING) && !has(dir, DLSS_GUARD_CRASHED));
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CLEAR);

    // an NGX call that never returns (no leave: the process died): the next start keeps NGX off, and every start after it
    dlss_guard_enter(dir, drv_a);
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CRASHED_BEFORE);
    assert(!has(dir, DLSS_GUARD_PENDING) && has(dir, DLSS_GUARD_CRASHED));
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CRASHED_BEFORE);
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CRASHED_BEFORE);

    // the identity changed (a driver update): NGX is tried again, and the old note is gone
    assert(dlss_guard_check(dir, drv_b) == DLSS_GUARD_CLEAR);
    assert(!has(dir, DLSS_GUARD_CRASHED));
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CLEAR);

    // a crash under one identity, noticed under another: it was another NGX that crashed
    dlss_guard_enter(dir, drv_a);
    assert(dlss_guard_check(dir, drv_b) == DLSS_GUARD_CLEAR);
    assert(!has(dir, DLSS_GUARD_PENDING) && !has(dir, DLSS_GUARD_CRASHED));

    // the identity is compared whole, not by prefix
    dlss_guard_enter(dir, drv_a);
    char longer[600];
    snprintf(longer, sizeof longer, "%s2", drv_a);
    assert(dlss_guard_check(dir, longer) == DLSS_GUARD_CLEAR);

    // CRLF and a trailing newline in an edited note do not matter
    char p[1200];
    assert(dlss_guard_path(dir, DLSS_GUARD_CRASHED, p, sizeof p));
    FILE *f = fopen(p, "wb");
    assert(f);
    fprintf(f, "%s\r\n", drv_a);
    fclose(f);
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CRASHED_BEFORE);
    dlss_guard_remove(dir, DLSS_GUARD_CRASHED);  // (what a player does to try again)
    assert(dlss_guard_check(dir, drv_a) == DLSS_GUARD_CLEAR);

    // a folder that cannot be written (here: missing): NGX is unguarded, never blocked, and nothing crashes
    char gone[1100];
    snprintf(gone, sizeof gone, "%s/no/such/folder", dir);
    assert(dlss_guard_check(gone, drv_a) == DLSS_GUARD_CLEAR);
    dlss_guard_enter(gone, drv_a);
    dlss_guard_leave(gone);
    assert(dlss_guard_check(gone, drv_a) == DLSS_GUARD_CLEAR);

    puts("NGX crash guard: clean start, normal call, a call that never returned, driver change, partial identity, edited note, unwritable folder passed");
    return 0;
}
