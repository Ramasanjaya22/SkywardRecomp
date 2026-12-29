#include "../runtime/steam_gyro_filter.h"
#include <assert.h>
#include <stdio.h>

static void check(const char *in, const char *expected) {
    char list[256];
    assert(strlen(in) < sizeof list);
    strcpy(list, in);
    bool changed = steam_gyro_filter(list);
    assert(changed == (strcmp(in, expected) != 0));
    assert(!strcmp(list, expected));
    assert(!steam_gyro_filter(list));
}

int main(void) {
    assert(!steam_gyro_filter(NULL));
    check("", "");
    check("0x28de/0x1304", "");
    check("0x28DE/0x1302, 0X28DE/0X1303 ,0x28de/0x1304", "");
    check("0x054c/0x0ce6,0x28de/0x1304,0x28de/0x1205", "0x054c/0x0ce6,0x28de/0x1205");
    check("0x28de/0x1304,0x1111/0x1304,0x28de/0x1304", "0x1111/0x1304");
    check("0x28de/0x13040,0x28de/0x1305", "0x28de/0x13040,0x28de/0x1305");
    check("@list,0x28de/0x1304", "@list,0x28de/0x1304");
    assert(steam_gyro_role(0x28de, 0x1304, false, true, true) == STEAM_MOTION);
    assert(steam_gyro_role(0x28de, 0x1302, true, false, false) == STEAM_CONTROLS);
    assert(steam_gyro_role(0x28de, 0x1302, true, true, true) == STEAM_NONE);
    assert(steam_gyro_role(0x28de, 0x1303, false, true, false) == STEAM_NONE);
    assert(steam_gyro_role(0x28de, 0x1205, false, true, true) == STEAM_NONE);
    assert(steam_gyro_role(0x054c, 0x1304, false, true, true) == STEAM_NONE);
    puts("Steam gyro filter: ok");
}
