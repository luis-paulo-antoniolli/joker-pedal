/* Joker Pedal - effect engine
 *
 * Two state banks (A/B) so switching effects crossfades over 10 ms instead
 * of clicking. Knob updates patch parameters in place - delay/chorus ring
 * buffers are never cleared while playing.
 *
 * Boot protection: the analog BIAS needs ~2.3 s to settle (LTspice settling
 * report), so output is muted for 2.5 s then ramped in over ~230 ms.
 * A one-pole DC blocker removes any residual ADC offset.
 */
#include "fx.h"
#include "knobs.h"
#include "effects.h"

#include <string.h>

#define FADE_LEN      480        /* 10 ms crossfade */
#define FADE_STEP     68         /* 32768 / 480 */
#define BOOT_MUTE_N   120000     /* 2.5 s @ 48 kHz */
#define BOOT_RAMP_STEP 3         /* ~230 ms fade-in */
#define DC_R_Q15      32604      /* 0.995 */

static od_q15_t     od[2];
static delay_q15_t  dly[2];
static trem_q15_t   trem[2];
static chorus_q15_t cho[2];
static reverb_q15_t rvb[2];

static fx_id_t cur_id, prev_id;
static int cur_bank, prev_bank;
static int32_t fade_gain = 32768;       /* 32768 = no fade active */

static int32_t dc_x, dc_y;
static uint32_t boot_n;
static int32_t boot_gain;

static const char *names[FX_COUNT] = {
    "overdrive", "delay", "tremolo", "chorus", "reverb"
};

static inline int16_t sat16(int32_t x)
{
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

static float kf(int i) { return knobs_get(i) * (1.0f / 32768.0f); }

/* ---- parameter mapping (mirrors the *_q15_init conversions) ---- */

static void load_od(od_q15_t *s)
{
    int32_t lp = s->lp;
    od_q15_init(s, 1.0f + 19.0f * kf(0), kf(1), kf(2));
    s->lp = lp;                          /* keep filter state: no click */
}

static void load_delay(delay_q15_t *s)
{
    int32_t k0 = knobs_get(0), k1 = knobs_get(1);
    int len = 2400 + (int)((k0 * 14400) >> 15);      /* 50..350 ms */
    if (len < 1) len = 1;
    if (len > DELAY_MAX_LEN - 1) len = DELAY_MAX_LEN - 1;
    s->len = len;
    s->fb_q15 = (k1 * 27852) >> 15;                  /* 0..0.85 */
    s->mix_q15 = knobs_get(2);
}

static void load_trem(trem_q15_t *s)
{
    uint32_t phase = s->phase;
    trem_q15_init(s, 0.5f + 11.5f * kf(0), kf(1));
    s->phase = phase;
}

static void load_chorus(chorus_q15_t *s)
{
    int32_t k1 = knobs_get(1);
    s->phase_inc = (int32_t)((0.3f + 2.7f * kf(0)) * 4294967296.0 / DSP_FS);
    s->base_samp_q8 = 184320;                        /* 15 ms center */
    s->depth_samp_q8 = 6291 + (int)((k1 * 31457) >> 15);  /* 2..12 ms */
    s->mix_q15 = knobs_get(2);
}

static void load_reverb(reverb_q15_t *s)
{
    /* patch coefficients only - comb/allpass tails keep ringing: no click */
    int32_t k0 = knobs_get(0), k1 = knobs_get(1);
    s->fb_q15    = 22937 + ((k0 * 9175) >> 15);       /* 0.70..0.98 */
    s->damp1_q15 = (k1 * 13107) >> 15;                /* 0..0.4    */
    s->damp2_q15 = 32768 - s->damp1_q15;
    s->mix_q15   = knobs_get(2);
}

static void load_bank(int bank, fx_id_t id, bool fresh)
{
    switch (id) {
    case FX_OD:     if (fresh) memset(&od[bank], 0, sizeof(od[bank]));
                    load_od(&od[bank]); break;
    case FX_DELAY:  if (fresh) memset(&dly[bank], 0, sizeof(dly[bank]));
                    load_delay(&dly[bank]); break;
    case FX_TREM:   if (fresh) memset(&trem[bank], 0, sizeof(trem[bank]));
                    load_trem(&trem[bank]); break;
    case FX_CHORUS: if (fresh) memset(&cho[bank], 0, sizeof(cho[bank]));
                    load_chorus(&cho[bank]); break;
    case FX_REVERB: if (fresh) memset(&rvb[bank], 0, sizeof(rvb[bank]));
                    load_reverb(&rvb[bank]); break;
    default: break;
    }
}

static int16_t run_bank(int bank, fx_id_t id, int16_t x)
{
    switch (id) {
    case FX_OD:     return od_q15_run(&od[bank], x);
    case FX_DELAY:  return delay_q15_run(&dly[bank], x);
    case FX_TREM:   return trem_q15_run(&trem[bank], x);
    case FX_CHORUS: return chorus_q15_run(&cho[bank], x);
    case FX_REVERB: return reverb_q15_run(&rvb[bank], x);
    default:        return x;
    }
}

/* ---- public API ---- */

void fx_init(fx_id_t boot_fx)
{
    if (boot_fx < 0 || boot_fx >= FX_COUNT) boot_fx = FX_OD;
    cur_id = prev_id = boot_fx;
    cur_bank = 0; prev_bank = 1;
    fade_gain = 32768;
    dc_x = dc_y = 0;
    boot_n = 0; boot_gain = 0;
    load_bank(cur_bank, cur_id, true);
}

void fx_select(fx_id_t id)
{
    if (id < 0 || id >= FX_COUNT || id == cur_id) return;
    prev_id = cur_id;
    prev_bank = cur_bank;
    cur_bank ^= 1;
    cur_id = id;
    load_bank(cur_bank, cur_id, true);
    fade_gain = 0;
}

fx_id_t fx_current(void) { return cur_id; }
const char *fx_name(fx_id_t id) { return names[id]; }

bool fx_parse_name(const char *name, fx_id_t *out)
{
    for (int i = 0; i < FX_COUNT; i++)
        if (strcmp(name, names[i]) == 0) { *out = (fx_id_t)i; return true; }
    return false;
}

void fx_params_update(void)
{
    load_bank(cur_bank, cur_id, false);
}

void fx_short_ramp(void)
{
    boot_n = BOOT_MUTE_N;   /* skip the 2.5 s mute, keep the fade-in */
    boot_gain = 0;
}

int16_t fx_run(int16_t x)
{
    /* DC blocker: y = x - x[n-1] + 0.995*y[n-1] */
    int32_t d = (int32_t)x - dc_x;
    dc_x = x;
    dc_y = d + ((DC_R_Q15 * dc_y) >> 15);
    int16_t xd = sat16(dc_y);

    int32_t y = run_bank(cur_bank, cur_id, xd);

    if (fade_gain < 32768) {
        int32_t yo = run_bank(prev_bank, prev_id, xd);
        y = yo + (((y - yo) * fade_gain) >> 15);
        fade_gain += FADE_STEP;
        if (fade_gain > 32768) fade_gain = 32768;
    }

    if (cur_id == FX_TREM)                 /* knob 3 = tremolo output level */
        y = (y * knobs_get(2)) >> 15;

    boot_n++;
    if (boot_n <= BOOT_MUTE_N) return 0;
    if (boot_gain < 32767) boot_gain += BOOT_RAMP_STEP;
    return sat16((y * boot_gain) >> 15);
}