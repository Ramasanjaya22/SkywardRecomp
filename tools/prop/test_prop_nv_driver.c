// Property test (regression of 625a2c39): NVIDIA's driverVersion packing. Round-trips, ignores bits 0..5, and
// nv_driver_at_least is exactly lexicographic (major, minor). -DPREFIX_VK_DECODE swaps in the VK_VERSION_* decoding
// the code used before the fix (minor = bits 12..21): must FAIL there (617.14 reads as minor 78), PASS now.
#include <stdio.h>
#include <stdint.h>
#include "hle/nv_driver_version.h"

#ifdef PREFIX_VK_DECODE
#define MINOR(v) (((v) >> 12) & 0x3FFu)
#else
#define MINOR(v) nv_driver_minor(v)
#endif
static uint64_t s = 0xD1B54A32D192ED03ull;
static uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static long bad;
#define CHK(c, ...) do { if (!(c)) { if (bad++ < 10) { printf("FAIL: " __VA_ARGS__); puts(""); } } } while (0)

int main(void) {
    for (long i = 0; i < 5000000; i++) {
        uint32_t maj = rnd() % 1024, mn = rnd() % 256, pt = rnd() % 256, low = rnd() & 63;
        uint32_t v = maj << 22 | mn << 14 | pt << 6 | low;
        CHK(nv_driver_major(v) == maj && MINOR(v) == mn && nv_driver_patch(v) == pt, "roundtrip %u.%u.%u", maj, mn, pt);
        uint32_t qmaj = rnd() % 1024, qmn = rnd() % 256;
        if (i & 1) { qmaj = maj; }
        bool want = maj > qmaj || (maj == qmaj && mn >= qmn);
        bool got = nv_driver_at_least(v, qmaj, qmn);
#ifdef PREFIX_VK_DECODE
        got = maj > qmaj || (maj == qmaj && MINOR(v) >= qmn);
#endif
        CHK(got == want, "at_least %u.%u vs %u.%u", maj, mn, qmaj, qmn);
    }
    CHK(nv_driver_major(617u << 22 | 14u << 14) == 617 && MINOR(617u << 22 | 14u << 14) == 14, "617.14 literal");
    printf("failures=%ld\nRESULT: %s\n", bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
