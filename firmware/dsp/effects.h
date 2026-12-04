/*
 * Pedal Joker — portable DSP effects core
 * ----------------------------------------
 * Sample-by-sample effects written to drop into an RP2040 I2S pipeline
 * (48 kHz, mono). Two numerics per effect:
 *   - float32 reference (used for host simulation / golden model)
 *   - Q15 fixed-point (RP2040 has no FPU — this is the production path)
 *
 * No malloc, no OS calls, static state: safe for core1 bare-metal.
 */
#ifndef PEDAL_EFFECTS_H
#define PEDAL_EFFECTS_H

#include <stdint.h>

#define DSP_FS        48000
#define DELAY_MAX_MS  360
#define DELAY_MAX_LEN (DSP_FS * DELAY_MAX_MS / 1000)   /* 17280 samples */

/* ------------------------------------------------------------------ float */
typedef struct {
    float drive;      /* 1 .. 20   */
    float tone;       /* 0 .. 1    */
    float level;      /* 0 .. 1    */
    float lp;         /* tone filter state */
    float dc;         /* asymmetric bias */
} od_f32_t;

typedef struct {
    float buf[DELAY_MAX_LEN];
    int   wr;
    float time_ms;    /* 50 .. 350 */
    float feedback;   /* 0 .. 0.85 */
    float mix;        /* 0 .. 1    */
} delay_f32_t;

typedef struct {
    float rate;       /* 0.5 .. 12 Hz */
    float depth;      /* 0 .. 1       */
    double phase;     /* double: float32 accumulation drifts ~0.2 samp/min */
} trem_f32_t;

typedef struct {
    float buf[4096];  /* ~85 ms window */
    int   wr;
    float rate;       /* LFO Hz */
    float depth_ms;   /* sweep  */
    float base_ms;    /* center delay */
    float mix;
    double phase;     /* double: float32 accumulation drifts ~0.2 samp/min */
} chorus_f32_t;

void od_f32_init(od_f32_t *s, float drive, float tone, float level);
float od_f32_run(od_f32_t *s, float x);
void delay_f32_init(delay_f32_t *s, float time_ms, float feedback, float mix);
float delay_f32_run(delay_f32_t *s, float x);
void trem_f32_init(trem_f32_t *s, float rate, float depth);
float trem_f32_run(trem_f32_t *s, float x);
void chorus_f32_init(chorus_f32_t *s, float rate, float depth_ms, float base_ms, float mix);
float chorus_f32_run(chorus_f32_t *s, float x);

/* Freeverb-style reverb: 8 damped comb filters + 4 allpass, mono.
 * Comb/allpass lengths are the classic Freeverb tunings scaled 44.1 -> 48 kHz. */
#define RVB_COMB_TOTAL 12000
#define RVB_AP_TOTAL   1701

typedef struct {
    float comb[RVB_COMB_TOTAL];
    float ap[RVB_AP_TOTAL];
    int   cidx[8], aidx[4];
    float filt[8];
    float fb, damp1, damp2, mix;
} reverb_f32_t;

/* -------------------------------------------------------------------- Q15 */
typedef struct {
    int32_t drive_q12;   /* gain 1..20 in Q12 */
    int32_t tone_q15;    /* LP coefficient    */
    int32_t level_q15;
    int32_t lp;          /* Q15 state */
} od_q15_t;

typedef struct {
    int16_t buf[DELAY_MAX_LEN];
    int     wr;
    int     len;         /* delay in samples */
    int32_t fb_q15;
    int32_t mix_q15;
} delay_q15_t;

typedef struct {
    int32_t phase_inc;   /* Q32 phase increment */
    uint32_t phase;
    int32_t depth_q15;
} trem_q15_t;

typedef struct {
    int16_t buf[4096];
    int     wr;
    uint32_t phase;
    int32_t phase_inc;
    int32_t base_samp_q8;   /* base delay, Q8 samples */
    int32_t depth_samp_q8;  /* sweep amplitude, Q8 samples */
    int32_t mix_q15;
} chorus_q15_t;

void od_q15_init(od_q15_t *s, float drive, float tone, float level);
int16_t od_q15_run(od_q15_t *s, int16_t x);
void delay_q15_init(delay_q15_t *s, float time_ms, float feedback, float mix);
int16_t delay_q15_run(delay_q15_t *s, int16_t x);
void trem_q15_init(trem_q15_t *s, float rate, float depth);
int16_t trem_q15_run(trem_q15_t *s, int16_t x);
void chorus_q15_init(chorus_q15_t *s, float rate, float depth_ms, float base_ms, float mix);
int16_t chorus_q15_run(chorus_q15_t *s, int16_t x);

typedef struct {
    int16_t comb[RVB_COMB_TOTAL];
    int16_t ap[RVB_AP_TOTAL];
    int     cidx[8], aidx[4];
    int32_t filt[8];          /* Q15 damping filter state */
    int32_t fb_q15;           /* comb feedback 0.70 .. 0.98 */
    int32_t damp1_q15, damp2_q15;
    int32_t mix_q15;
} reverb_q15_t;

void reverb_f32_init(reverb_f32_t *s, float roomsize, float damp, float mix);
float reverb_f32_run(reverb_f32_t *s, float x);
void reverb_q15_init(reverb_q15_t *s, float roomsize, float damp, float mix);
int16_t reverb_q15_run(reverb_q15_t *s, int16_t x);

#endif /* PEDAL_EFFECTS_H */