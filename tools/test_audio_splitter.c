// Splitters (#29): a voice with no mix id feeds the destinations its splitter lists (SNDI), channel c the c-th of them,
// then every channels-th after it; each destination (SNDD, its own id) adds to a mix with its own volumes. A stereo voice
// must stay stereo, and must not pick up another splitter's destinations (sound panning after another voice).
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "../runtime/services/audio.c"

Settings g_settings = {.volume = 1, .reverb = true};
pthread_mutex_t g_klock = PTHREAD_MUTEX_INITIALIZER;
Service *service_new(const char *name, ServiceHandler h, void *state) { abort(); }
void ipc_return_object(IpcResp *resp, Service *s) { abort(); }
void kernel_signal(KObject *o) { abort(); }
KEvent *kernel_create_event_pair(uint32_t *writable, uint32_t *readable) { abort(); }

enum { N = 8, NSPL = 2, NDST = 4 };

static uint8_t *put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); return p + 4; }

// SNDI: magic, id, sample rate, destination count, the destination ids, then 12 unused bytes
static uint8_t *info(uint8_t *p, int32_t id, int32_t a, int32_t b) {
    p = put32(p, 0x49444E53), p = put32(p, (uint32_t)id), p = put32(p, 32000), p = put32(p, 2);
    p = put32(p, (uint32_t)a), p = put32(p, (uint32_t)b);
    return p + 0xC;
}

// SNDD (version 1, 0x70): magic, id, volumes[24], mix id, in use
static uint8_t *dest(uint8_t *p, int32_t id, int buf, float vol) {
    memset(p, 0, 0x70);
    put32(p, 0x44444E53), put32(p + 4, (uint32_t)id);
    memcpy(p + 8 + 4 * buf, &vol, 4);
    put32(p + 0x68, 0);  // the final mix
    p[0x6C] = 1;
    return p + 0x70;
}

int main(void) {
    float mixbuf[MIXBUF_MAX * N];
    Mix mix = {.used = 1, .volume = 1, .bufs = 2, .buf = mixbuf};
    Voice voices[2] = {0};  // r.voices = 2: the stereo voice and an unused one
    ChanState chst[2] = {0};
    ChanRes chres[2] = {0};
    Renderer r = {.sample_rate = 32000, .sample_count = N, .voices = 2, .voice = voices, .chst = chst, .chres = chres,
                  .mix = &mix, .nmix = 1, .splitters = NSPL};
    r.spl = calloc(NSPL, sizeof *r.spl), r.nspl = NSPL;
    r.dst = calloc(NDST, sizeof *r.dst), r.ndst = NDST;

    // Splitter 0 (another sound, right only) owns destinations 0 and 1; splitter 1 (music) owns 2 -> left, 3 -> right.
    uint8_t blob[0x400] = {0}, *p = blob;
    p = put32(p, 0x48444E53), p = put32(p, 2), p = put32(p, NDST), p = blob + 0x20;
    p = info(p, 0, 0, 1);
    p = info(p, 1, 2, 3);
    p = dest(p, 0, 1, 1.0f);
    p = dest(p, 1, 1, 1.0f);
    p = dest(p, 2, 0, 1.0f);
    p = dest(p, 3, 1, 1.0f);
    splitter_update(&r, blob, p);

    // A later update with no SNDI keeps the links and only changes volumes (the game sends infos once).
    uint8_t blob2[0x100] = {0};
    p = blob2;
    p = put32(p, 0x48444E53), p = put32(p, 0), p = put32(p, 1), p = blob2 + 0x20;
    p = dest(p, 0, 1, 0.5f);
    splitter_update(&r, blob2, p);
    assert(r.dst[0].vol[1] == 0.5f && r.dst[2].vol[0] == 1.0f);

    // A looping stereo PCM16 voice through splitter 1: left 1000, right 2000.
    int16_t pcm[2 * 64];
    for (int i = 0; i < 64; i++) pcm[2 * i] = 1000, pcm[2 * i + 1] = 2000;
    voices[0] = (Voice){.in_use = 1, .is_new = 1, .play_state = 0, .fmt = 2, .chans = 2, .rate = 32000, .pitch = 1,
                    .volume = 1, .wb_count = 1, .mix_id = -1, .splitter_id = 1, .chan_ids = {0, 1}};
    voices[0].wb[0] = (WaveBuf){.addr = (uintptr_t)pcm, .size = sizeof pcm, .start = 0, .end = 64, .loop = 1, .loop_count = -1};
    for (int i = 1; i < WB_COUNT; i++) voices[0].wb[i].sent = 1;
    float stereo[2 * N];
    for (int frame = 0; frame < 3; frame++) {
        render_frame(&r, stereo);
        if (frame == 0) continue;  // the resampler's history (HIST) is still silent at the start of frame 0
        for (int i = 0; i < N; i++) {
            if (fabsf(mixbuf[i] - 1000) > 0.5f || fabsf(mixbuf[N + i] - 2000) > 0.5f) {
                printf("frame %d sample %d: left %.1f right %.1f, want 1000 / 2000\n", frame, i, mixbuf[i], mixbuf[N + i]);
                return 1;
            }
        }
    }
    printf("splitter routing: stereo voice stays left/right through its own destinations\n");
    return 0;
}
