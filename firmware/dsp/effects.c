/*
 * Pedal Joker — DSP effects implementation (float32 reference + Q15 production)
 * See effects.h. All effects are sample-by-sample, allocation-free.
 */
#include "effects.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ================================================================== float */

/* output saturation — mirrors the DAC full-scale limit and the Q15 sat16 */
static inline float satf(float x)
{
    if (x > 1.0f) return 1.0f;
    if (x < -1.0f) return -1.0f;
    return x;
}

/* cubic soft clip: y = 1.5x - 0.5x^3 for |x|<=1, else +/-1 (C1-smooth).
 * Same curve as the Q15 path so fixed-point can be validated against it. */
static inline float softclip(float x)
{
    if (x > 1.0f) return 1.0f;
    if (x < -1.0f) return -1.0f;
    return 1.5f * x - 0.5f * x * x * x;
}

void od_f32_init(od_f32_t *s, float drive, float tone, float level)
{
    s->drive = drive;
    s->level = level;
    /* tone knob 0..1 -> 800 Hz .. 8 kHz one-pole LP */
    float fc = 800.0f * powf(10.0f, tone);
    s->tone = 1.0f - expf(-2.0f * (float)M_PI * fc / DSP_FS);
    s->lp = 0.0f;
    s->dc = softclip(0.3f);   /* asymmetric bias, removed after clipping */
}

float od_f32_run(od_f32_t *s, float x)
{
    float v = softclip(x * s->drive + 0.3f) - s->dc;
    s->lp += s->tone * (v - s->lp);
    return satf(s->lp * s->level);
}

void delay_f32_init(delay_f32_t *s, float time_ms, float feedback, float mix)
{
    memset(s->buf, 0, sizeof(s->buf));
    s->wr = 0;
    s->time_ms = time_ms;
    s->feedback = feedback;
    s->mix = mix;
}

float delay_f32_run(delay_f32_t *s, float x)
{
    int len = (int)(s->time_ms * DSP_FS / 1000.0f);
    int rd = s->wr - len;
    if (rd < 0) rd += DELAY_MAX_LEN;
    float wet = s->buf[rd];
    s->buf[s->wr] = x + s->feedback * wet;
    if (++s->wr >= DELAY_MAX_LEN) s->wr = 0;
    return satf(x * (1.0f - s->mix) + wet * s->mix);
}

void trem_f32_init(trem_f32_t *s, float rate, float depth)
{
    s->rate = rate;
    s->depth = depth;
    s->phase = 0.0f;
}

float trem_f32_run(trem_f32_t *s, float x)
{
    s->phase += (double)s->rate / DSP_FS;
    if (s->phase >= 1.0) s->phase -= 1.0;
    float g = 1.0f - s->depth * 0.5f * (1.0f + sinf(2.0f * (float)M_PI * (float)s->phase));
    return x * g;
}

void chorus_f32_init(chorus_f32_t *s, float rate, float depth_ms, float base_ms, float mix)
{
    memset(s->buf, 0, sizeof(s->buf));
    s->wr = 0;
    s->rate = rate;
    s->depth_ms = depth_ms;
    s->base_ms = base_ms;
    s->mix = mix;
    s->phase = 0.0f;
}

float chorus_f32_run(chorus_f32_t *s, float x)
{
    s->buf[s->wr] = x;
    s->phase += (double)s->rate / DSP_FS;
    if (s->phase >= 1.0) s->phase -= 1.0;
    float d_samp = (s->base_ms + s->depth_ms * sinf(2.0f * (float)M_PI * (float)s->phase))
                   * DSP_FS / 1000.0f;
    int d0 = (int)d_samp;
    float frac = d_samp - d0;
    int i0 = s->wr - d0;      if (i0 < 0) i0 += 4096;
    int i1 = i0 - 1;          if (i1 < 0) i1 += 4096;
    float wet = s->buf[i0] + frac * (s->buf[i1] - s->buf[i0]);
    if (++s->wr >= 4096) s->wr = 0;
    return satf(x * (1.0f - s->mix) + wet * s->mix);
}

/* ===================================================================== Q15 */

static inline int16_t sat16(int32_t x)
{
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

/* cubic soft clip: y = 1.5x - 0.5x^3 for |x|<=1, else +/-1 (C1-smooth) */
static inline int32_t softclip_q15(int32_t v)
{
    if (v > 32768) return 32767;
    if (v < -32768) return -32767;
    int32_t v2 = (v * v) >> 15;          /* Q15, <= 32768 */
    int32_t v3 = (v2 * v) >> 15;         /* Q15 */
    return v + (v >> 1) - (v3 >> 1);
}

/* 256-entry sine LUT, Q15 */
static const int16_t sin_lut[256] = {
        0,    804,   1608,   2410,   3212,   4011,   4808,   5602,
     6393,   7179,   7962,   8739,   9512,  10278,  11039,  11793,
    12539,  13279,  14010,  14732,  15446,  16151,  16846,  17530,
    18204,  18868,  19519,  20159,  20787,  21403,  22005,  22594,
    23170,  23731,  24279,  24811,  25329,  25832,  26319,  26790,
    27245,  27683,  28105,  28510,  28898,  29268,  29621,  29956,
    30273,  30571,  30852,  31113,  31356,  31580,  31785,  31971,
    32137,  32285,  32412,  32521,  32609,  32678,  32728,  32757,
    32767,  32757,  32728,  32678,  32609,  32521,  32412,  32285,
    32137,  31971,  31785,  31580,  31356,  31113,  30852,  30571,
    30273,  29956,  29621,  29268,  28898,  28510,  28105,  27683,
    27245,  26790,  26319,  25832,  25329,  24811,  24279,  23731,
    23170,  22594,  22005,  21403,  20787,  20159,  19519,  18868,
    18204,  17530,  16846,  16151,  15446,  14732,  14010,  13279,
    12539,  11793,  11039,  10278,   9512,   8739,   7962,   7179,
     6393,   5602,   4808,   4011,   3212,   2410,   1608,    804,
        0,   -804,  -1608,  -2410,  -3212,  -4011,  -4808,  -5602,
    -6393,  -7179,  -7962,  -8739,  -9512, -10278, -11039, -11793,
   -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530,
   -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
   -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790,
   -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
   -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971,
   -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
   -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285,
   -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
   -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683,
   -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
   -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868,
   -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
   -12539, -11793, -11039, -10278,  -9512,  -8739,  -7962,  -7179,
    -6393,  -5602,  -4808,  -4011,  -3212,  -2410,  -1608,   -804,
};

/* interpolated sine from the 256-entry LUT, Q32 phase -> Q15 sine.
 * Interpolation removes the truncation error of a plain LUT index,
 * which otherwise shifts the chorus delay by up to ~3 samples. */
static inline int32_t sin_q15(uint32_t phase)
{
    uint32_t idx = phase >> 24;
    int32_t frac = (phase >> 8) & 0xFFFF;          /* Q16 within the step */
    int32_t a = sin_lut[idx & 255];
    int32_t b = sin_lut[(idx + 1) & 255];
    return a + (((b - a) * frac) >> 16);
}

void od_q15_init(od_q15_t *s, float drive, float tone, float level)
{
    s->drive_q12 = (int32_t)(drive * 4096.0f);
    float fc = 800.0f * powf(10.0f, tone);
    s->tone_q15 = (int32_t)((1.0f - expf(-2.0f * (float)M_PI * fc / DSP_FS)) * 32768.0f);
    s->level_q15 = (int32_t)(level * 32768.0f);
    s->lp = 0;
}

int16_t od_q15_run(od_q15_t *s, int16_t x)
{
    int32_t v = ((int32_t)x * s->drive_q12) >> 12;   /* Q15, may exceed 1 */
    v = softclip_q15(v + 9830) - softclip_q15(9830); /* +0.3 asymmetry */
    s->lp += (s->tone_q15 * (v - s->lp)) >> 15;
    return sat16((s->lp * s->level_q15) >> 15);
}

void delay_q15_init(delay_q15_t *s, float time_ms, float feedback, float mix)
{
    memset(s->buf, 0, sizeof(s->buf));
    s->wr = 0;
    s->len = (int)(time_ms * DSP_FS / 1000.0f);
    s->fb_q15 = (int32_t)(feedback * 32768.0f);
    s->mix_q15 = (int32_t)(mix * 32768.0f);
}

int16_t delay_q15_run(delay_q15_t *s, int16_t x)
{
    int rd = s->wr - s->len;
    if (rd < 0) rd += DELAY_MAX_LEN;
    int32_t wet = s->buf[rd];
    s->buf[s->wr] = sat16(x + ((s->fb_q15 * wet) >> 15));
    if (++s->wr >= DELAY_MAX_LEN) s->wr = 0;
    int32_t dry = ((int32_t)x * (32768 - s->mix_q15)) >> 15;
    return sat16(dry + ((s->mix_q15 * wet) >> 15));
}

/* ================================================================== reverb */
/* Freeverb-style: 8 parallel damped combs -> 4 series allpass.
 * Classic Freeverb tunings (44.1 kHz) scaled by 48/44.1. */
static const int comb_len[8] = {1215, 1293, 1390, 1476, 1548, 1623, 1695, 1760};
static const int comb_off[8] = {0, 1215, 2508, 3898, 5374, 6922, 8545, 10240};
static const int ap_len[4]   = {605, 480, 371, 245};
static const int ap_off[4]   = {0, 605, 1085, 1456};

void reverb_f32_init(reverb_f32_t *s, float roomsize, float damp, float mix)
{
    memset(s, 0, sizeof(*s));
    s->fb    = 0.7f + 0.28f * roomsize;   /* Freeverb scalable room */
    s->damp1 = 0.4f * damp;
    s->damp2 = 1.0f - s->damp1;
    s->mix   = mix;
}

float reverb_f32_run(reverb_f32_t *s, float x)
{
    float in = x * 0.015f;                /* Freeverb fixed input gain */
    float acc = 0.0f;
    for (int c = 0; c < 8; c++) {
        int i = comb_off[c] + s->cidx[c];
        float out = s->comb[i];
        s->filt[c] = out * s->damp2 + s->filt[c] * s->damp1;
        s->comb[i] = satf(in + s->filt[c] * s->fb);
        if (++s->cidx[c] >= comb_len[c]) s->cidx[c] = 0;
        acc += out;
    }
    for (int a = 0; a < 4; a++) {
        int i = ap_off[a] + s->aidx[a];
        float bufout = s->ap[i];
        s->ap[i] = satf(acc + bufout * 0.5f);
        acc = bufout - acc;
        if (++s->aidx[a] >= ap_len[a]) s->aidx[a] = 0;
    }
    return satf(x * (1.0f - s->mix) + acc * s->mix);
}

void reverb_q15_init(reverb_q15_t *s, float roomsize, float damp, float mix)
{
    memset(s, 0, sizeof(*s));
    s->fb_q15    = (int32_t)((0.7f + 0.28f * roomsize) * 32768.0f);
    s->damp1_q15 = (int32_t)(0.4f * damp * 32768.0f);
    s->damp2_q15 = 32768 - s->damp1_q15;
    s->mix_q15   = (int32_t)(mix * 32768.0f);
}

int16_t reverb_q15_run(reverb_q15_t *s, int16_t x)
{
    int32_t in = ((int32_t)x * 492) >> 15;   /* 0.015 */
    int32_t acc = 0;
    for (int c = 0; c < 8; c++) {
        int i = comb_off[c] + s->cidx[c];
        int32_t out = s->comb[i];
        s->filt[c] = ((out * s->damp2_q15) >> 15)
                   + ((s->filt[c] * s->damp1_q15) >> 15);
        s->comb[i] = sat16(in + ((s->filt[c] * s->fb_q15) >> 15));
        if (++s->cidx[c] >= comb_len[c]) s->cidx[c] = 0;
        acc += out;
    }
    for (int a = 0; a < 4; a++) {
        int i = ap_off[a] + s->aidx[a];
        int32_t bufout = s->ap[i];
        s->ap[i] = sat16(acc + (bufout >> 1));
        acc = bufout - acc;
        if (++s->aidx[a] >= ap_len[a]) s->aidx[a] = 0;
    }
    int32_t wet = sat16(acc);
    int32_t dry = ((int32_t)x * (32768 - s->mix_q15)) >> 15;
    return sat16(dry + ((wet * s->mix_q15) >> 15));
}

void trem_q15_init(trem_q15_t *s, float rate, float depth)
{
    s->phase_inc = (int32_t)(rate * 4294967296.0 / DSP_FS);
    s->phase = 0;
    s->depth_q15 = (int32_t)(depth * 32768.0f);
}

int16_t trem_q15_run(trem_q15_t *s, int16_t x)
{
    s->phase += (uint32_t)s->phase_inc;
    int32_t sn = sin_q15(s->phase);
    /* g = 1 - depth*(0.5 + 0.5*sin) in Q15 */
    int32_t g = 32768 - ((s->depth_q15 * (32768 + sn)) >> 16);
    return sat16(((int32_t)x * g) >> 15);
}

void chorus_q15_init(chorus_q15_t *s, float rate, float depth_ms, float base_ms, float mix)
{
    memset(s->buf, 0, sizeof(s->buf));
    s->wr = 0;
    s->phase = 0;
    s->phase_inc = (int32_t)(rate * 4294967296.0 / DSP_FS);
    s->base_samp_q8 = (int32_t)(base_ms * DSP_FS / 1000.0f * 256.0f);
    s->depth_samp_q8 = (int32_t)(depth_ms * DSP_FS / 1000.0f * 256.0f);
    s->mix_q15 = (int32_t)(mix * 32768.0f);
}

int16_t chorus_q15_run(chorus_q15_t *s, int16_t x)
{
    s->buf[s->wr] = x;
    s->phase += (uint32_t)s->phase_inc;
    int32_t sn = sin_q15(s->phase);
    int32_t d_q8 = s->base_samp_q8 + ((s->depth_samp_q8 * sn) >> 15);
    int d0 = d_q8 >> 8;
    int32_t frac = d_q8 & 255;                       /* Q8 */
    int i0 = s->wr - d0;  if (i0 < 0) i0 += 4096;
    int i1 = i0 - 1;      if (i1 < 0) i1 += 4096;
    int32_t a = s->buf[i0], b = s->buf[i1];
    int32_t wet = a + (((b - a) * frac) >> 8);
    if (++s->wr >= 4096) s->wr = 0;
    int32_t dry = ((int32_t)x * (32768 - s->mix_q15)) >> 15;
    return sat16(dry + ((s->mix_q15 * wet) >> 15));
}