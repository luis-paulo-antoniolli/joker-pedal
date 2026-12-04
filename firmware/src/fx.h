/* Joker Pedal - effect engine: selection, crossfade, knob mapping, boot ramp */
#ifndef PEDAL_FX_H
#define PEDAL_FX_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    FX_OD = 0,      /* overdrive: drive / tone / level   */
    FX_DELAY,       /* delay:     time / feedback / mix  */
    FX_TREM,        /* tremolo:   rate / depth / level   */
    FX_CHORUS,      /* chorus:    rate / depth / mix     */
    FX_REVERB,      /* reverb:    room / damp / mix      */
    FX_COUNT
} fx_id_t;

void fx_init(fx_id_t boot_fx);
void fx_select(fx_id_t id);          /* click-free 10 ms crossfade */
fx_id_t fx_current(void);
const char *fx_name(fx_id_t id);
bool fx_parse_name(const char *name, fx_id_t *out);

void fx_params_update(void);         /* re-map knobs (call when knobs_changed) */
int16_t fx_run(int16_t x);           /* DC block -> effect -> boot ramp */
void fx_short_ramp(void);            /* 230 ms fade-in (after preset save) */

#endif /* PEDAL_FX_H */