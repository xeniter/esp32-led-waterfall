#include "waterfall_panel.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define LED_PIN 10
/* Low before the data so the first bit starts cleanly, and at least 280 us
 * low afterwards, which latches every WS2812 variant (400 SPI bits = 125 us). */
#define PAD_HEAD 16u
#define PAD_TAIL 120u
static DMA_ATTR uint8_t wire[(PAD_HEAD + WF_LEDS * WF_LED_BYTES + PAD_TAIL + 3u) & ~3u];
static spi_device_handle_t leds;
static const gpio_num_t key_pin[WF_KEYS] = {
    [WF_KEY_LEFT_TOP] = 4, [WF_KEY_LEFT_BOTTOM] = 3, [WF_KEY_RIGHT_TOP] = 6, [WF_KEY_RIGHT_BOTTOM] = 7};

void wf_panel_init(void) {
    const spi_bus_config_t bus = {
        .mosi_io_num = LED_PIN,
        .miso_io_num = -1,
        .sclk_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(wire),
    };
    const spi_device_interface_config_t device = {
        .clock_speed_hz = 3200000,
        .spics_io_num = -1,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &device, &leds));
    gpio_config_t keys = {.mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    for (unsigned k = 0; k < WF_KEYS; k++) keys.pin_bit_mask |= UINT64_C(1) << key_pin[k];
    ESP_ERROR_CHECK(gpio_config(&keys));
}

void wf_panel_show(const wf_state_t *state, const wf_scroll_t *scroll, unsigned palette, unsigned brightness,
                   unsigned bar, bool bar_auto) {
    static wf_light_t light[256];
    static unsigned light_palette = WF_PALETTES, light_brightness;
    if (palette != light_palette || brightness != light_brightness) {
        for (unsigned l = 0; l < 256; l++) light[l] = wf_color_light(palette, (uint8_t)l, brightness);
        light_palette = palette;
        light_brightness = brightness;
    }
    static spi_transaction_t t = {.length = sizeof(wire) * 8, .tx_buffer = wire,
    };
    static bool sending;
    spi_transaction_t *done;
    if (sending) ESP_ERROR_CHECK(spi_device_get_trans_result(leds, &done, portMAX_DELAY));
    const uint8_t on = (uint8_t)brightness, dim = (uint8_t)((brightness + 15) / 16);
    for (unsigned y = 0; y < WF_ROWS; y++) {
        const uint8_t *now = state->level[y], *next = y ? state->level[y - 1] : scroll->incoming;
        for (unsigned x = 0; x < WF_COLS; x++) {
            wf_rgb_t c = wf_mix(light[now[x]], light[next[x]], scroll->phase);
            if (bar && x == 0) {
                /* White: manual gain. Green: automatic. */
                uint8_t v = WF_ROWS - y <= bar ? on : 0;
                c = (wf_rgb_t){bar_auto ? 0 : v, v ? v : dim, bar_auto ? 0 : v};
            }
            wf_encode_led(wire + PAD_HEAD + wf_led_index(x, y) * WF_LED_BYTES, c);
        }
    }
    /* The buffer lies outside the SRAM bank that the modem owns during a dump,
     * so the transfer may overlap captures. */
    ESP_ERROR_CHECK(spi_device_queue_trans(leds, &t, portMAX_DELAY));
    sending = true;
}

bool wf_panel_keys(wf_event_t events[WF_KEYS]) {
    static wf_button_t buttons[WF_KEYS];
    static int64_t next;
    int64_t now = esp_timer_get_time();
    if (now < next) return false;
    next = now + 5000;
    for (unsigned k = 0; k < WF_KEYS; k++) events[k] = wf_button(&buttons[k], !gpio_get_level(key_pin[k]));
    return true;
}
