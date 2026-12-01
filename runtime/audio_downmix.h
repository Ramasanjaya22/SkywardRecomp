// audren device sink -> stereo downmix (issue #29): the sink's input slots are mix buffers in channel-slot order, and
// the fold into the two ears depends on how many inputs the game opened. Ryujinx only downmixes a 6-input sink
// (DownMixSurroundToStereoCommand with DefaultSurroundToStereoCoefficients); a mono or quad sink folded into the front
// pair alone, so a mono sink played on the left ear only. Fronts pass at 1.0, centre and surrounds at 0.707 (equal
// power), LFE at 0.251; mono goes to both ears at 0.707 so its power is preserved on headphones. Pure math, no game
// state: tools/test_audio_downmix.c, tools/test_audio_downmix.py.
#pragma once

#define ADMX_FRONT  1.0f    // FL / FR
#define ADMX_CENTER 0.707f  // FC, both ears
#define ADMX_LFE    0.251f  // low frequency, both ears
#define ADMX_BACK   0.707f  // BL / BR

// ch: the sink's input channels (mix-buffer scale, ~PCM16), n: how many the game opened (0..6; more fold like 6).
// Writes the unclamped ear mixes into *l / *r. Slot order per layout: 1 mono; 2 FL FR; 3 FL FR FC;
// 4 FL FR BL BR; 5 FL FR FC BL BR; 6 FL FR FC LFE BL BR.
static inline void audio_downmix(float const *ch, int n, float *l, float *r) {
    float L = 0, R = 0;
    if (n <= 0) {
    } else if (n == 1) {  // mono: both ears, equal power
        L = R = ADMX_CENTER * ch[0];
    } else if (n == 2) {
        L = ch[0];
        R = ch[1];
    } else if (n == 3) {
        L = ch[0] + ADMX_CENTER * ch[2];
        R = ch[1] + ADMX_CENTER * ch[2];
    } else if (n == 4) {  // quad: no centre, surrounds at equal power
        L = ch[0] + ADMX_BACK * ch[2];
        R = ch[1] + ADMX_BACK * ch[3];
    } else if (n == 5) {
        L = ch[0] + ADMX_CENTER * ch[2] + ADMX_BACK * ch[3];
        R = ch[1] + ADMX_CENTER * ch[2] + ADMX_BACK * ch[4];
    } else {  // 6 (and anything past it): 5.1
        L = ch[0] + ADMX_CENTER * ch[2] + ADMX_LFE * ch[3] + ADMX_BACK * ch[4];
        R = ch[1] + ADMX_CENTER * ch[2] + ADMX_LFE * ch[3] + ADMX_BACK * ch[5];
    }
    *l = L;
    *r = R;
}

// The sink mix in one step: fold, scale mix-buffer floats (-32768..32767) to device floats and clamp to -1..1
// (the mix buffers can sum past full scale; the device must never see it).
static inline void audio_downmix_stereo(float const *ch, int n, float out[2]) {
    float l, r;
    audio_downmix(ch, n, &l, &r);
    out[0] = l < -32768.f ? -1.f : l > 32767.f ? 1.f : l / 32768.f;
    out[1] = r < -32768.f ? -1.f : r > 32767.f ? 1.f : r / 32768.f;
}
