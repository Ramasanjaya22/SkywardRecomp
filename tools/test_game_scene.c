// SS's game scene signal (runtime/hle/game_scene.h): no game, no GPU. The holder is the game's global for the scene pointer.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "../runtime/hle/game_scene.h"

int main(void) {
    static uint64_t holder;  // (the game's global: 8-aligned BSS)
    uint64_t addr = (uint64_t)(uintptr_t)&holder;

    holder = 0;
    assert(!game_scene_alive(addr, 0));            // no scene: the title, the file select, loading, a reboot
    holder = 0x7123456780ull;
    assert(game_scene_alive(addr, 0));             // the scene exists: in play
    assert(!game_scene_alive(addr, 1));            // the start screen is up: nothing is loaded, so nothing is read
    holder = 0;
    assert(!game_scene_alive(addr, 0));            // the scene is destroyed: the global is cleared again
    assert(!game_scene_alive(0, 0) && !game_scene_alive(0, 1));  // a build with no address: never in play, and no read at 0

    puts("SS game scene signal: no scene, scene up, start screen, destroyed, no address passed");
    return 0;
}
