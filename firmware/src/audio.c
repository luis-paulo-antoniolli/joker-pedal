/* Joker Pedal - full-duplex I2S audio driver (PIO0 + DMA ping-pong)
 *
 * SM0: i2s_duplex  - generates BCK/LRCK, shifts DAC_DIN out and ADC_DOUT in
 * SM1: i2s_mclk    - 256*fs master clock for the PCM1808 (slave mode)
 * 4 DMA channels: TX buf0/buf1 -> PIO TX FIFO, PIO RX FIFO -> RX buf0/buf1,
 * each pair chained into a continuous ping-pong. CPU processes one 64-frame
 * block (1.33 ms) while DMA streams the other.
 */
#include "audio.h"
#include "audio.pio.h"

#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/gpio.h"
#include "pico/time.h"

#define PIO_AUDIO   pio0
#define SM_I2S      0
#define SM_MCLK     1

/* sys_clk 125 MHz: duplex SM = 4*BCK, mclk SM = 2*MCLK, MCLK = 4*BCK exact */
#define CLKDIV_I2S  10.171875f   /* 10 + 44/256 */
#define CLKDIV_MCLK 5.0859375f   /*  5 + 22/256 */

static int32_t tx_buf[2][AUDIO_WORDS] __attribute__((aligned(4)));
static int32_t rx_buf[2][AUDIO_WORDS] __attribute__((aligned(4)));

static int dma_tx[2], dma_rx[2];
static uint off_i2s;
static volatile uint32_t rx_ready, tx_free;

static void dma_isr(void)
{
    uint32_t ints = dma_hw->ints0;
    for (int i = 0; i < 2; i++) {
        if (ints & (1u << dma_tx[i])) {
            dma_hw->ints0 = 1u << dma_tx[i];
            tx_free |= 1u << i;
        }
        if (ints & (1u << dma_rx[i])) {
            dma_hw->ints0 = 1u << dma_rx[i];
            rx_ready |= 1u << i;
        }
    }
}

static void dma_config(int ch, bool tx, int buf_idx, int chain_to)
{
    dma_channel_config c = dma_channel_get_default_config(ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_dreq(&c, pio_get_dreq(PIO_AUDIO, SM_I2S, tx));
    channel_config_set_chain_to(&c, chain_to);
    if (tx) {
        channel_config_set_read_increment(&c, true);
        channel_config_set_write_increment(&c, false);
        dma_channel_configure(ch, &c, &PIO_AUDIO->txf[SM_I2S],
                              tx_buf[buf_idx], AUDIO_WORDS, false);
    } else {
        channel_config_set_read_increment(&c, false);
        channel_config_set_write_increment(&c, true);
        dma_channel_configure(ch, &c, rx_buf[buf_idx],
                              &PIO_AUDIO->rxf[SM_I2S], AUDIO_WORDS, false);
    }
    dma_channel_set_irq0_enabled(ch, true);
}

void audio_init(void)
{
    uint off_mclk = pio_add_program(PIO_AUDIO, &i2s_mclk_program);
    off_i2s = pio_add_program(PIO_AUDIO, &i2s_duplex_program);

    i2s_duplex_program_init(PIO_AUDIO, SM_I2S, off_i2s,
                            PIN_ADC_DOUT, PIN_DAC_DIN, PIN_BCK);
    i2s_mclk_program_init(PIO_AUDIO, SM_MCLK, off_mclk, PIN_MCLK);
    pio_sm_set_clkdiv(PIO_AUDIO, SM_I2S, CLKDIV_I2S);
    pio_sm_set_clkdiv(PIO_AUDIO, SM_MCLK, CLKDIV_MCLK);

    dma_tx[0] = dma_claim_unused_channel(true);
    dma_tx[1] = dma_claim_unused_channel(true);
    dma_rx[0] = dma_claim_unused_channel(true);
    dma_rx[1] = dma_claim_unused_channel(true);

    irq_set_exclusive_handler(DMA_IRQ_0, dma_isr);
    irq_set_enabled(DMA_IRQ_0, true);

    audio_start();
}

void audio_start(void)
{
    for (int i = 0; i < 2; i++)
        for (int w = 0; w < AUDIO_WORDS; w++)
            tx_buf[i][w] = 0;
    rx_ready = tx_free = 0;

    pio_sm_clear_fifos(PIO_AUDIO, SM_I2S);
    pio_sm_restart(PIO_AUDIO, SM_I2S);
    pio_sm_restart(PIO_AUDIO, SM_MCLK);
    pio_sm_clkdiv_restart(PIO_AUDIO, SM_I2S);
    pio_sm_clkdiv_restart(PIO_AUDIO, SM_MCLK);

    /* re-establish ISR word alignment, then jump to the program entry
     * (pio_sm_restart alone would land on wrap_target and skip it) */
    pio_sm_exec(PIO_AUDIO, SM_I2S, pio_encode_set(pio_y, 30));
    pio_sm_exec(PIO_AUDIO, SM_I2S, pio_encode_in(pio_pins, 32));
    pio_sm_exec(PIO_AUDIO, SM_I2S, pio_encode_in(pio_pins, 31));
    pio_sm_clear_fifos(PIO_AUDIO, SM_I2S);
    pio_sm_exec(PIO_AUDIO, SM_I2S, pio_encode_jmp(off_i2s));

    dma_config(dma_tx[0], true,  0, dma_tx[1]);
    dma_config(dma_tx[1], true,  1, dma_tx[0]);
    dma_config(dma_rx[0], false, 0, dma_rx[1]);
    dma_config(dma_rx[1], false, 1, dma_rx[0]);

    /* start only the head of each chain - chain-to triggers the partner.
     * Starting both RX channels would split words across the two buffers. */
    dma_start_channel_mask((1u << dma_tx[0]) | (1u << dma_rx[0]));
    pio_enable_sm_mask_in_sync(PIO_AUDIO, (1u << SM_I2S) | (1u << SM_MCLK));
}

void audio_stop(void)
{
    for (int i = 0; i < 2; i++) {
        dma_channel_abort(dma_tx[i]);
        dma_channel_abort(dma_rx[i]);
        dma_channel_set_irq0_enabled(dma_tx[i], false);
        dma_channel_set_irq0_enabled(dma_rx[i], false);
    }
    pio_sm_set_enabled(PIO_AUDIO, SM_I2S, false);
    pio_sm_set_enabled(PIO_AUDIO, SM_MCLK, false);
    dma_hw->ints0 = (1u << dma_tx[0]) | (1u << dma_tx[1]) |
                    (1u << dma_rx[0]) | (1u << dma_rx[1]);
    rx_ready = tx_free = 0;
}

bool audio_poll(int32_t **rx, int32_t **tx)
{
    uint32_t m = rx_ready & tx_free;
    if (!m) return false;
    int idx = (m & 1u) ? 0 : 1;
    rx_ready &= ~(1u << idx);
    tx_free  &= ~(1u << idx);
    *rx = rx_buf[idx];
    *tx = tx_buf[idx];
    return true;
}