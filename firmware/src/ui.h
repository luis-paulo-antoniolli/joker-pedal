/* Joker Pedal - UI: footswitch, USB serial commands, flash preset */
#ifndef PEDAL_UI_H
#define PEDAL_UI_H

#include <stdbool.h>
#include "fx.h"

/* optional footswitch: free GPIO, button to GND, internal pull-up */
#define PIN_FOOTSW 15

void ui_init(fx_id_t *boot_fx);
/* call once per audio block; returns true if audio was restarted (preset
 * save) - the caller must skip the current block in that case */
bool ui_update(void);

#endif /* PEDAL_UI_H */