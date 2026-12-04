/* Joker Pedal - RP2040 guitar DSP pedal firmware (hardware r10)
 *
 * Signal path: PCM1808 -> PIO+DMA (48 kHz, Q15) -> effect -> PCM5102A
 * Core0 runs everything: one 64-frame block (1.33 ms) of DSP per DMA
 * ping-pong interrupt, ~150 us of work -> plenty of headroom for UI/USB.
 */
#include "pico/stdlib.h"

#include "audio.h"
#include "knobs.h"
#include "fx.h"
#include "ui.h"

#include <stdio.h>

int main(void)
{
    stdio_init_all();

    fx_id_t boot_fx = FX_OD;
    ui_init(&boot_fx);          /* loads flash preset if present */
    fx_init(boot_fx);
    knobs_init();
    audio_init();

    printf("\nJoker Pedal r10 | RP2040 @ 125 MHz | 48 kHz I2S\n");
    printf("boot effect: %s (type 'help' for commands)\n", fx_name(fx_current()));

    for (;;) {
        int32_t *rx, *tx;
        if (!audio_poll(&rx, &tx)) {
            tight_loop_contents();
            continue;
        }

        knobs_update();
        if (ui_update())        /* preset save restarted audio: skip block */
            continue;
        if (knobs_changed())
            fx_params_update();

        for (int f = 0; f < AUDIO_BLOCK_FRAMES; f++) {
            int16_t x = audio_rx_q15(rx[2 * f]);      /* L; VINL=VINR on r10 */
            int16_t y = fx_run(x);
            int32_t w = audio_tx_word(y);
            tx[2 * f] = w;
            tx[2 * f + 1] = w;
        }
    }
    return 0;
}