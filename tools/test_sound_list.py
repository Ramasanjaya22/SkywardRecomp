"""SS HD's actor sound list walks (runtime/hle/sound_list.c, tools/patches.py; issues #56, #62, #69).

1. tools/test_sound_list.c against the real sound_list.c: a valid list is walked whole and never written to; a node that
   is not the actor's own (another actor's, zeroed, unmapped) ends the walk and the list is repaired.
2. The five walks' patches, as gen.py emits them (head select + next load), in a loop of the game's shape, linked with the
   real sound_list.c: the #69 list (a node whose next is a dead actor's sentinel) is walked to its end without a fault.
No game files needed; needs clang (or CC)."""
import os
import shlex
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import game_addresses  # noqa: E402

CC = shlex.split(os.environ.get('CC', 'clang'))
SRC = ROOT / 'runtime/hle/sound_list.c'


def build(out, *sources):
    subprocess.run(CC + ['-std=gnu11', '-Wall', '-Werror', '-O1', '-Iruntime', *map(str, sources), '-o', str(out)],
                   cwd=ROOT, check=True)


LOOP = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct Cpu { uint64_t x[32]; uint64_t pc; } Cpu;
uint64_t rt_sound_list_first(uint64_t head, uint64_t end);
uint64_t rt_sound_list_next(uint64_t cur, uint64_t end);
static _Alignas(16) uint8_t arena[0x2000];
int kernel_data_regions(uint64_t *addr, uint64_t *size, int max) {
    if (max < 1) return 0;
    addr[0] = (uint64_t)(uintptr_t)arena; size[0] = sizeof arena; return 1;
}
int rt_unit_heap_contains(uint64_t p, uint64_t len) { (void)p; (void)len; return 0; }
static uint64_t *W(uint64_t p) { return (uint64_t *)(uintptr_t)p; }
static uint64_t A(int off) { return (uint64_t)(uintptr_t)(arena + off); }
#define NODE @NODE@
#define SENT @SENT@
#define HEAD @HEAD@
static int walk(uint64_t owner, uint64_t *seen) {  /* the game's loop: head select, body, next load, cmp / b.ne */
    Cpu cc, *c = &cc;
    memset(c, 0, sizeof cc);
    int n = 0;
    c->x[SENT] = owner + 0xd8;
    c->x[HEAD] = W(owner)[0x100 / 8];
    @CSEL@
    if (c->x[NODE] == c->x[SENT]) return 0;
    do {
        if (n == 16) return -1;
        seen[n++] = c->x[NODE];
        @NEXT@
    } while (c->x[NODE] != c->x[SENT]);
    return n;
}
int main(void) {
    uint64_t seen[16], a = A(0), b = A(0x800), x = A(0x1000), y = A(0x1040), e = a + 0xd8;
    /* a valid two-node list */
    W(e)[4] = y, W(e)[5] = x, W(e)[6] = 2;
    W(x)[1] = a, W(x)[4] = e, W(x)[5] = y;
    W(y)[1] = a, W(y)[4] = x, W(y)[5] = e;
    int n = walk(a, seen);
    if (n != 2 || seen[0] != x || seen[1] != y) { printf("valid list: %d nodes\n", n); return 1; }
    /* issue #69: the node's next is a dead actor's (zeroed) sentinel */
    W(e)[4] = x, W(x)[5] = b + 0xd8, W(e)[6] = 1;
    n = walk(a, seen);
    if (n != 1 || seen[0] != x || W(x)[5] != e) { printf("#69 list: %d nodes\n", n); return 1; }
    printf("ok\n");
    return 0;
}
'''


def walk_patches(version):
    """Each walk's two patches as gen.py takes them, against a copy of its instructions: the head select, a body of
    loads padding it out to the walk's own length, the next load and the cmp after it."""
    game_addresses.select_version(version)
    sys.modules.pop('patches', None)
    import patches
    for site, node, sent, nxt in patches.SOUND_LIST_WALKS:
        words = [0x9a800000 | 8 << 16 | sent << 5 | node]                    # csel node, sent, x8, eq
        words += [0xf9400800 | node << 5] * (nxt // 4 - 1)                    # ldr x0, [node, #0x10] (the body)
        words += [0xf9401400 | node << 5 | node, 0xeb00001f | sent << 16 | node << 5]  # ldr node, [node, #0x28]; cmp
        gen = SimpleNamespace(nso=SimpleNamespace(image=bytearray(b''.join(struct.pack('<I', w) for w in words))),
                              base=site)
        yield site, node, sent, patches.PATCHES[site](gen, site), patches.PATCHES[site + nxt](gen, site + nxt)


with tempfile.TemporaryDirectory() as directory:
    d = Path(directory)
    exe = d / 'sound-list-test'
    build(exe, 'tools/test_sound_list.c', SRC)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    print(run.stdout, end='')
    assert run.returncode == 0 and 'all checks passed' in run.stdout, 'sound list checks failed'

    checked = 0
    for version in game_addresses.VERSIONS:
        for site, node, sent, csel, nxt in walk_patches(version):
            src = LOOP
            for key, value in (('NODE', node), ('SENT', sent), ('HEAD', 8), ('CSEL', csel), ('NEXT', nxt)):
                src = src.replace(f'@{key}@', str(value))
            (d / 'loop.c').write_text(src)
            build(d / 'loop', d / 'loop.c', SRC)
            run = subprocess.run([str(d / 'loop')], capture_output=True, text=True)
            assert run.returncode == 0 and run.stdout.strip() == 'ok', f'{version} walk at {site:#x}: {run.stdout}{run.stderr}'
            checked += 1
    assert checked == 10, checked
    print(f'{checked} patched walks: the #69 list ends at the last good node')
print('sound list: all checks passed')
