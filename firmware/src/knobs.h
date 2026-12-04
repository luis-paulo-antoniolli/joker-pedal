/* Joker Pedal - knob scanning (GPIO26/27/28 = ADC0/1/2, hardware r10) */
#ifndef PEDAL_KNOBS_H
#define PEDAL_KNOBS_H

#include <stdint.h>
#include <stdbool.h>

#define KNOB_COUNT 3

void knobs_init(void);
/* call once per audio block: samples all 3 pots, EMA-smooths (alpha 1/16) */
void knobs_update(void);
/* smoothed value, Q15 0..32767 */
int32_t knobs_get(int i);
/* true when any knob moved more than the hysteresis threshold since last check */
bool knobs_changed(void);

#endif /* PEDAL_KNOBS_H */