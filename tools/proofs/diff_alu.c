// Differential test of the REAL runtime/cpu.h ALU helpers against an independent reference (unsigned __int128 /
// __builtin_*_overflow). Closes the model-vs-code gap of prove_alu.py. Edge values + 1e7 xorshift cases per helper.
#include <stdio.h>
#include <stdlib.h>
#include "cpu.h"

static uint64_t s = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static const uint64_t edge[] = {0, 1, 2, 0x7f, 0x80, 0xff, 0x7fffffffull, 0x80000000ull, 0xffffffffull, 0x100000000ull,
                                0x7fffffffffffffffull, 0x8000000000000000ull, 0xffffffffffffffffull, 0xfffffffffffffffeull};
static long bad;
#define CHK(cond, ...) do { if (!(cond)) { if (bad++ < 10) { printf("FAIL: " __VA_ARGS__); printf("\n"); } } } while (0)
static uint64_t flags_ref(int n, int z, int c, int v) { return (uint64_t)n << 31 | (uint64_t)z << 30 | (uint64_t)c << 29 | (uint64_t)v << 28; }

#define TEST_N(N, T, ST)                                                                                            \
static void test##N(T a, T b, int cin) {                                                                            \
    Cpu c; memset(&c, 0, sizeof c);                                                                                 \
    T r; int ov; int cy;                                                                                            \
    /* adds */                                                                                                      \
    ov = __builtin_add_overflow((ST)a, (ST)b, (ST *)&r); cy = __builtin_add_overflow(a, b, &r);                      \
    CHK(adds##N(&c, a, b) == r && c.nzcv == flags_ref((ST)r < 0, r == 0, cy, ov), "adds" #N " %llx %llx", (unsigned long long)a, (unsigned long long)b); \
    /* subs: a-b */                                                                                                 \
    ov = __builtin_sub_overflow((ST)a, (ST)b, (ST *)&r); cy = !__builtin_sub_overflow(a, b, &r);                     \
    CHK(subs##N(&c, a, b) == r && c.nzcv == flags_ref((ST)r < 0, r == 0, cy, ov), "subs" #N " %llx %llx", (unsigned long long)a, (unsigned long long)b); \
    /* adcs / sbcs reference through widened arithmetic */                                                          \
    c.nzcv = (uint64_t)cin << 29;                                                                                   \
    { __int128 us = (__int128)a + (__int128)b + cin, ss = (__int128)(ST)a + (__int128)(ST)b + cin;                  \
      T rr = (T)us; int rc = (unsigned __int128)rr != (unsigned __int128)us; int rv = (__int128)(ST)rr != ss;       \
      CHK(adcs##N(&c, a, b) == rr && c.nzcv == flags_ref((ST)rr < 0, rr == 0, rc, rv), "adcs" #N " %llx %llx c%d", (unsigned long long)a, (unsigned long long)b, cin); } \
    c.nzcv = (uint64_t)cin << 29;                                                                                   \
    { T nb = (T)~b; __int128 us = (__int128)a + (__int128)nb + cin, ss = (__int128)(ST)a + (__int128)(ST)nb + cin;  \
      T rr = (T)us; int rc = (unsigned __int128)rr != (unsigned __int128)us; int rv = (__int128)(ST)rr != ss;       \
      CHK(sbcs##N(&c, a, b) == rr && c.nzcv == flags_ref((ST)rr < 0, rr == 0, rc, rv), "sbcs" #N " %llx %llx c%d", (unsigned long long)a, (unsigned long long)b, cin); \
      c.nzcv = (uint64_t)cin << 29; CHK(sbc##N(&c, a, b) == rr, "sbc" #N); CHK(adc##N(&c, a, b) == (T)(a + b + cin), "adc" #N); } \
    /* sdiv/udiv */                                                                                                 \
    { T ud = b ? a / b : 0; CHK(udiv##N(a, b) == ud, "udiv" #N);                                                    \
      T sd = !b ? 0 : (((ST)a == (ST)((T)1 << (N - 1)) && (ST)b == -1) ? a : (T)((ST)a / (ST)b)); CHK(sdiv##N(a, b) == sd, "sdiv" #N " %llx %llx", (unsigned long long)a, (unsigned long long)b); } \
    /* cls: count of consecutive bits equal to the sign bit, excluding it */                                        \
    { int n = 0; for (int i = N - 2; i >= 0 && ((a >> i) & 1) == ((a >> (N - 1)) & 1); i--) n++;                    \
      CHK(cls##N(a) == (T)n, "cls" #N " %llx got %llu want %d", (unsigned long long)a, (unsigned long long)cls##N(a), n); } \
    { int n = 0; for (int i = N - 1; i >= 0 && !((a >> i) & 1); i--) n++; CHK(clz##N(a) == (T)n, "clz" #N); }        \
}
TEST_N(32, uint32_t, int32_t)
TEST_N(64, uint64_t, int64_t)

int main(void) {
    long cases = 0;
    int ne = sizeof edge / sizeof *edge;
    for (int i = 0; i < ne; i++) for (int j = 0; j < ne; j++) for (int ci = 0; ci < 2; ci++) {
        test64(edge[i], edge[j], ci); test32((uint32_t)edge[i], (uint32_t)edge[j], ci); cases += 2;
    }
    for (long i = 0; i < 10000000; i++) {
        uint64_t a = rnd(), b = rnd();
        if (i & 1) b = a + (rnd() & 3) - 1;     // near-equal operands stress carry/overflow boundaries
        test64(a, b, i & 2 ? 1 : 0); test32((uint32_t)a, (uint32_t)b, i & 4 ? 1 : 0); cases += 2;
    }
    printf("cases=%ld failures=%ld\nRESULT: %s\n", cases, bad, bad ? "FAILED" : "TESTED OK (not a proof)");
    return bad != 0;
}
