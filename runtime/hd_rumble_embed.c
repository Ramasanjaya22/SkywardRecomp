// RenHDrum's library inside the executable (tools/fetch_renhdrum.sh, the Makefile): HD Rumble needs no separate download.
// Without RENHDRUM_EMBED_FILE (the library could not be fetched, ARM64, macOS) nothing is embedded and the Controls tab
// offers the download instead (hd_rumble_setup.h).
#include <stddef.h>

#ifdef RENHDRUM_EMBED_FILE
#ifdef _WIN32
#define RH_SECTION ".pushsection .rdata,\"dr\"\n"
#else
#define RH_SECTION ".pushsection .rodata\n"
#endif
__asm__(RH_SECTION
        ".balign 16\n"
        ".globl rh_embed_start\n"
        "rh_embed_start:\n"
        ".incbin \"" RENHDRUM_EMBED_FILE "\"\n"
        ".globl rh_embed_end\n"
        "rh_embed_end:\n"
        ".byte 0\n"
        ".popsection\n");
extern const unsigned char rh_embed_start[], rh_embed_end[];
const void *hd_rumble_embedded(size_t *size) {
    *size = (size_t)(rh_embed_end - rh_embed_start);
    return *size ? rh_embed_start : NULL;
}
#else
const void *hd_rumble_embedded(size_t *size) {
    *size = 0;
    return NULL;
}
#endif
