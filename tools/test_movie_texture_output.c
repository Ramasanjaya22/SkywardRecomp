/* Game-free check of the movie decoder's output-buffer mode (runtime/hle/movie.c dec_get_output_buffer).
 *
 * Skyward Sword's player asks for a decoded frame by passing a Buffer whose base points at a small wrapper: its
 * first word is the NvnTexture the frame must be rendered into, and capacity is the RGBA frame size (w*h*4). The
 * LA player instead passed capacity 8. Any other buffer is a plain byte buffer (NV12 in host memory). Mistaking
 * the texture buffer for a byte buffer leaves the movie black while its subtitles and audio play (GH#22).
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "runtime/rt.h"
#include "runtime/hle.h"
#include "runtime/settings.h"
#include "runtime/nvn/nvn.h"

void *hle_alloc(uint64_t size) { return calloc(1, size); }
uint64_t guest_sym(const char *name) { (void)name; return 0; }
void guest_call(Cpu *c, uint64_t addr) { (void)c; (void)addr; }
uint64_t hle_register(const char *name, HostFn fn) { (void)name; (void)fn; return 0; }
uint64_t input_buttons_now(void) { return 0; }
volatile int g_inject_plus;
const char *g_romfs_dir = "";
Settings g_settings;
uint64_t rt_ticks(void) { return 0; }
void run_timer_ending_movie(void) {}
void run_timer_title(void) {}
bool romfs_file_info(const char *path, uint64_t *off, uint64_t *size) { (void)path, (void)off, (void)size; return false; }
ssize_t romfs_pread(void *dst, uint64_t off, uint64_t size) { (void)dst, (void)off, (void)size; return -1; }
void pace_hitch(const char *why) { (void)why; }

static NvnTexture *uploaded, *uploaded_rgba;
static int uploads, uploads_rgba;
static const void *known_texture;  // the one live host texture this fixture knows (runtime/nvn/objects.c registry)
bool nvn_texture_known(const void *p) { return p && p == known_texture; }
void renderer_upload_rgba(NvnTexture *t, const void *rgba, uint32_t w, uint32_t h, uint32_t stride) {
    (void)rgba, (void)w, (void)h, (void)stride;
    uploaded_rgba = t, uploads_rgba++;
}
bool renderer_upload_nv12(NvnTexture *t, const void *nv12, uint32_t w, uint32_t h, uint32_t stride, uint32_t uv_off) {
    (void)nv12, (void)w, (void)h, (void)stride, (void)uv_off;
    uploaded = t, uploads++;
    return true;
}

#include "runtime/hle/movie.c"

// One GetOutputBuffer call: d is the decoder state, b the guest's Buffer. Returns the guest's result code.
static uint64_t get_output(Decoder *d, MBuffer *b, int index) {
    uint64_t object[2] = {0, (uint64_t)(uintptr_t)d};  // self: vtable @0, host state @8 (self_state)
    Cpu c = {0};
    c.x[0] = (uintptr_t)object;
    c.x[1] = (uint64_t)index;
    c.x[2] = (uintptr_t)b;
    dec_get_output_buffer(&c);
    return c.x[0];
}

static void decoder_init(Decoder *d) {
    memset(d, 0, sizeof *d);
    pthread_mutex_init(&d->lock, NULL);
    d->video = true;
    d->width = 320;
    d->height = 240;
    d->stride = 512;
    d->out_cap = (uint32_t)(d->stride * ((d->height + 15) & ~15) * 3 / 2);
    d->out_mem[0] = calloc(1, d->out_cap);
    d->out_size[0] = d->out_cap;
}

int main(void) {
    Decoder d;
    decoder_init(&d);
    NvnTexture tex = {0};       // the game's video texture
    NvnTexture *wrapper[1] = {&tex};  // the guest wrapper object: first word = the texture
    known_texture = &tex;

    // SS: capacity is the RGBA frame size, base points at the wrapper -> the frame goes into the texture.
    MBuffer b = {.base = (uint64_t)(uintptr_t)wrapper, .capacity = (uint64_t)d.width * d.height * 4};
    uploads = 0, uploaded = NULL;
    assert(get_output(&d, &b, 0) == 0);
    assert(uploads == 1 && uploaded == &tex);
    assert(b.base == (uint64_t)(uintptr_t)wrapper);  // (the guest keeps its own buffer)

    // LA: the capacity-8 sentinel also names a texture.
    MBuffer la = {.base = (uint64_t)(uintptr_t)wrapper, .capacity = 8};
    uploads = 0, uploaded = NULL;
    assert(get_output(&d, &la, 0) == 0);
    assert(uploads == 1 && uploaded == &tex);

    // A buffer sized like an RGBA frame whose base is not a live texture handle stays a byte buffer (no crash, no
    // upload): the capacity alone never selects the texture path.
    NvnTexture *stranger[1] = {(NvnTexture *)0x1234};
    MBuffer fake = {.base = (uint64_t)(uintptr_t)stranger, .capacity = (uint64_t)d.width * d.height * 4};
    uploads = 0, uploaded = NULL;
    assert(get_output(&d, &fake, 0) == 0);
    assert(uploads == 0 && fake.base == (uint64_t)(uintptr_t)d.out_mem[0]);

    // Any other buffer is a byte buffer: the host hands the guest its NV12 frame and draws nothing.
    MBuffer plain = {.base = (uint64_t)(uintptr_t)wrapper, .capacity = d.out_cap};
    uploads = 0, uploaded = NULL;
    assert(get_output(&d, &plain, 0) == 0);
    assert(uploads == 0);
    assert(plain.base == (uint64_t)(uintptr_t)d.out_mem[0]);
    assert(plain.capacity == d.out_cap && plain.size == (int32_t)d.out_size[0]);

    // An audio decoder never takes the texture path, even with the same capacity.
    d.video = false;
    MBuffer audio = {.base = (uint64_t)(uintptr_t)wrapper, .capacity = (uint64_t)d.width * d.height * 4};
    uploads = 0;
    assert(get_output(&d, &audio, 0) == 0);
    assert(uploads == 0 && audio.base == (uint64_t)(uintptr_t)d.out_mem[0]);

    puts("movie texture output: ok");
    return 0;
}
