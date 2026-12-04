/* Joker Pedal - full-duplex I2S audio driver (PIO + DMA ping-pong) */
#ifndef PEDAL_AUDIO_H
#define PEDAL_AUDIO_H

#include <stdint.h>
#include <stdbool.h>

#define AUDIO_FS           48000          /* nominal (actual 48.003 kHz, +64 ppm) */
#define AUDIO_BLOCK_FRAMES 64             /* 1.33 ms per block */
#define AUDIO_WORDS        (AUDIO_BLOCK_FRAMES * 2)   /* interleaved L/R */

/* Pin map - hardware r10 (hardware/netlist.json) */
#define PIN_MCLK    8
#define PIN_ADC_DOUT 9
#define PIN_BCK     10
#define PIN_LRCK    11
#define PIN_DAC_DIN 12

void audio_init(void);
void audio_stop(void);
void audio_start(void);

/* Non-blocking: when a RX block is full and the matching TX block is free,
 * returns true and points at both buffers (interleaved L/R, 24-bit in the
 * upper bits of each 32-bit word). Fill tx, then it goes out automatically. */
bool audio_poll(int32_t **rx, int32_t **tx);

/* 24-bit codec words <-> Q15 */
static inline int16_t audio_rx_q15(int32_t w) { return (int16_t)(w >> 16); }
static inline int32_t audio_tx_word(int16_t q) { return (uint32_t)(int32_t)q << 16; }

#endif /* PEDAL_AUDIO_H */