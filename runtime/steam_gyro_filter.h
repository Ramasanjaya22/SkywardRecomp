#pragma once
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

static inline bool steam_gyro_enabled(void) {
    const char *mode = getenv("LARECOMP_STEAM_GYRO");
    return mode && !strcmp(mode, "1");
}

typedef enum { STEAM_NONE, STEAM_CONTROLS, STEAM_MOTION } SteamGyroRole;
static inline SteamGyroRole steam_gyro_role(unsigned vendor, unsigned product, bool steam, bool gyro, bool accel) {
    if (vendor != 0x28de || product < 0x1302 || product > 0x1304) return STEAM_NONE;
    if (steam && !gyro) return STEAM_CONTROLS;
    if (!steam && gyro && accel) return STEAM_MOTION;
    return STEAM_NONE;
}

// SDL's ignore list is a comma-separated list of 0xVID/0xPID pairs. Keep
// other devices (including other Valve products) under Steam Input control.
static inline bool steam_gyro_filter(char *list) {
    if (!list || *list == '@') return false;  // SDL also accepts a file reference
    char *out = list;
    bool changed = false;
    for (char *p = list; *p;) {
        char *end = strchr(p, ',');
        if (!end) end = p + strlen(p);
        char *next = *end ? end + 1 : end;
        char *id = p + strspn(p, " \t");
        size_t len = (size_t)(end - id);
        while (len && (id[len-1] == ' ' || id[len-1] == '\t')) len--;
        // Steam Controller 2026: USB, Bluetooth, Puck (same IDs as RenHDrum).
        if (len == 13 && !strncasecmp(id, "0x28de/0x130", 12) && id[12] >= '2' && id[12] <= '4') {
            changed = true;
        } else if (end != p) {
            if (out != list) *out++ = ',';
            memmove(out, p, end - p);
            out += end - p;
        }
        p = next;
    }
    *out = 0;
    return changed;
}
