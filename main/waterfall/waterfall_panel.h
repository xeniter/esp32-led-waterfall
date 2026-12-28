/* 10x20 WS2812 panel (github.com/hackwinkel/10x20_LED_screen): LEDs and buttons.
 * With CONFIG_ESP_SDR_WATERFALL_RING a ring of 24 LEDs, see ring_core.h. */
#pragma once
#include "sdkconfig.h"
#if CONFIG_ESP_SDR_WATERFALL_RING
#include "ring_core.h"
#else
#include "waterfall_core.h"
#endif

typedef enum { WF_KEY_LEFT_TOP, WF_KEY_LEFT_BOTTOM, WF_KEY_RIGHT_TOP, WF_KEY_RIGHT_BOTTOM, WF_KEYS } wf_key_t;

/* Call after burst_serial_init(), which resets all free GPIOs. */
void wf_panel_init(void);
/* The picture moved down by phase / 256 LEDs, with `incoming` entering on top. */
typedef struct {
    uint8_t incoming[WF_COLS];
    unsigned phase;
} wf_scroll_t;

/* Starts the 6 ms transfer and returns; waits if the previous one still runs.
 * bar > 0 draws a gauge of that many LEDs over the left column. */
void wf_panel_show(const wf_state_t *state, const wf_scroll_t *scroll, unsigned palette, unsigned brightness,
                   unsigned bar, bool bar_auto);
#if CONFIG_ESP_SDR_WATERFALL_RING
/* The ring averages every capture over about `ms`. `floor` may be NULL. */
void wf_panel_capture(const float power[WF_COLS], const float *floor, unsigned ms);
unsigned wf_panel_level(unsigned led);
#endif
/* Fills in the event of every button. False if it is too early to sample. */
bool wf_panel_keys(wf_event_t events[WF_KEYS]);
