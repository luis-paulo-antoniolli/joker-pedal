/* Joker Pedal - UI: footswitch + USB serial + flash preset
 *
 * The r10 board has no footswitch/LED, but USB D+/D- are wired and GPIO15
 * is free. Controls:
 *   - optional momentary button GPIO15 -> GND (internal pull-up):
 *       short press = next effect, hold 1 s = save boot preset to flash
 *   - USB CDC serial (115200-style terminal, any baud): help / fx <n|name>
 *       / next / save / status
 * Preset lives in the last 4 KB flash sector (W25Q16, 2 MB).
 */
#include "ui.h"
#include "audio.h"
#include "knobs.h"

#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/address_mapped.h"

#include <stdio.h>
#include <string.h>

#define PRESET_MAGIC 0x4A4B5231u   /* "JKR1" */
#define PRESET_OFF   (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)

typedef struct {
    uint32_t magic;
    uint32_t fx;
    uint32_t inv;      /* ~fx: cheap integrity check */
} preset_t;

static uint8_t flash_page[256] __attribute__((aligned(256)));

static void save_preset(void)
{
    preset_t p = { PRESET_MAGIC, (uint32_t)fx_current(), ~(uint32_t)fx_current() };
    memset(flash_page, 0, sizeof(flash_page));
    memcpy(flash_page, &p, sizeof(p));

    printf("saving preset: %s\n", fx_name(fx_current()));
    audio_stop();                          /* flash ops stall XIP: no audio fetch */
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(PRESET_OFF, FLASH_SECTOR_SIZE);
    flash_range_program(PRESET_OFF, flash_page, sizeof(flash_page));
    restore_interrupts(irq);
    audio_start();
    fx_short_ramp();
    printf("saved.\n");
}

void ui_init(fx_id_t *boot_fx)
{
    gpio_init(PIN_FOOTSW);
    gpio_set_dir(PIN_FOOTSW, GPIO_IN);
    gpio_pull_up(PIN_FOOTSW);

    const preset_t *p = (const preset_t *)(XIP_BASE + PRESET_OFF);
    if (p->magic == PRESET_MAGIC && p->inv == ~p->fx && p->fx < FX_COUNT)
        *boot_fx = (fx_id_t)p->fx;
}

/* ---- footswitch (debounced ~20 ms, polled per audio block) ---- */
static int sw_stable = 1, sw_cand = 1, sw_cnt = 0;   /* 1 = released */
static uint32_t press_blocks;
static bool long_done;

static bool footswitch_poll(void)
{
    bool restarted = false;
    int raw = gpio_get(PIN_FOOTSW) ? 1 : 0;
    if (raw == sw_cand) {
        if (sw_cnt < 15) sw_cnt++;
    } else {
        sw_cand = raw;
        sw_cnt = 0;
    }
    if (sw_cnt == 15 && sw_cand != sw_stable) {
        sw_stable = sw_cand;
        if (!sw_stable) {
            press_blocks = 0;
            long_done = false;
        } else if (!long_done) {
            fx_select((fx_id_t)((fx_current() + 1) % FX_COUNT));
            printf("fx: %s\n", fx_name(fx_current()));
        }
    }
    if (!sw_stable) {
        press_blocks++;
        if (press_blocks >= 750 && !long_done) {   /* ~1 s hold */
            long_done = true;
            save_preset();
            restarted = true;
        }
    }
    return restarted;
}

/* ---- USB serial commands ---- */
static char line[64];
static int line_len;

static bool usb_poll(void)
{
    bool restarted = false;
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\r' || c == '\n') {
            line[line_len] = 0;
            if (line_len == 0) continue;
            if (!strcmp(line, "help")) {
                printf("commands: fx <0-4|overdrive|delay|tremolo|chorus|reverb>, "
                       "next, save, status, help\n");
            } else if (!strncmp(line, "fx ", 3)) {
                const char *a = line + 3;
                fx_id_t id;
                if (a[0] >= '0' && a[0] < '0' + FX_COUNT && a[1] == 0) {
                    id = (fx_id_t)(a[0] - '0');
                } else if (!fx_parse_name(a, &id)) {
                    printf("unknown effect: %s\n", a);
                    line_len = 0;
                    continue;
                }
                fx_select(id);
                printf("fx: %s\n", fx_name(fx_current()));
            } else if (!strcmp(line, "next")) {
                fx_select((fx_id_t)((fx_current() + 1) % FX_COUNT));
                printf("fx: %s\n", fx_name(fx_current()));
            } else if (!strcmp(line, "save")) {
                save_preset();
                restarted = true;
            } else if (!strcmp(line, "status")) {
                printf("fx=%s knobs=%ld,%ld,%ld\n", fx_name(fx_current()),
                       (long)knobs_get(0), (long)knobs_get(1), (long)knobs_get(2));
            } else {
                printf("unknown command: %s (try help)\n", line);
            }
            line_len = 0;
        } else if (line_len < (int)sizeof(line) - 1) {
            line[line_len++] = (char)c;
        }
    }
    return restarted;
}

bool ui_update(void)
{
    bool restarted = footswitch_poll();
    restarted |= usb_poll();
    return restarted;
}