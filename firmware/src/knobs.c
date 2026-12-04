/* Joker Pedal - knob scanning: 12-bit ADC, EMA smoothing, change hysteresis */
#include "knobs.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"

#define KNOB_HYST_Q15 96   /* ~0.3% of travel: ignores ADC noise, tracks turns */

static const uint8_t knob_gpio[KNOB_COUNT] = {26, 27, 28};
static int32_t smooth[KNOB_COUNT];      /* Q15 */
static int32_t applied[KNOB_COUNT];     /* last value handed to the effects */

void knobs_init(void)
{
    adc_init();
    for (int i = 0; i < KNOB_COUNT; i++) {
        adc_gpio_init(knob_gpio[i]);
        smooth[i] = 0;
        applied[i] = -1;   /* force first parameter load */
    }
}

void knobs_update(void)
{
    for (int i = 0; i < KNOB_COUNT; i++) {
        adc_select_input(i);                    /* ADC0..2 = GPIO26..28 */
        int32_t raw = adc_read() << 3;          /* 12-bit -> Q15 */
        smooth[i] += (raw - smooth[i]) >> 4;    /* EMA alpha = 1/16 */
    }
}

int32_t knobs_get(int i)
{
    return smooth[i];
}

bool knobs_changed(void)
{
    bool changed = false;
    for (int i = 0; i < KNOB_COUNT; i++) {
        int32_t d = smooth[i] - applied[i];
        if (d > KNOB_HYST_Q15 || d < -KNOB_HYST_Q15) {
            applied[i] = smooth[i];
            changed = true;
        }
    }
    return changed;
}