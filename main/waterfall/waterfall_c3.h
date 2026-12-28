/* Runs the waterfall on the C3 receiver while no host uses the serial port.
 * Included by targets/esp32c3/receiver.c, whose receiver state it borrows. */
#pragma once
#include "waterfall_panel.h"

#define WF_BLOCKS     12u /* FFTs per capture: 960 samples, 12 us */
#define WF_CLIP       505
#define WF_GAIN_START 60u
#define WF_GAIN_LOW   20u
/* Measured on the panel: above about 69 noise rises as fast as the signal and
 * clipping starts, so only the buttons go further. One index is about 1 dB. */
#define WF_GAIN_AUTO_MAX 69u
#define WF_GAIN_STEP     3u
#define WF_AGC_US        100000

/* Settings after power-on, as chosen on the panel ("WF?" prints the current
 * ones). WF_DEFAULT_MANUAL 0 starts with automatic gain instead. */
#if CONFIG_ESP_SDR_WATERFALL_RING
#define WF_DEFAULT_MANUAL     0
#define WF_DEFAULT_BRIGHTNESS 1u /* index into wf_brightness */
#define WF_DEFAULT_SPEED      1u /* index into wf_row_ms */
#else
#define WF_DEFAULT_MANUAL     1
#define WF_DEFAULT_BRIGHTNESS 2u /* index into wf_brightness */
#define WF_DEFAULT_SPEED      3u /* index into wf_row_ms */
#endif
#define WF_DEFAULT_GAIN       54u
#define WF_DEFAULT_PALETTE    1u /* 0 heat, 1 fire, 2 green */
/* Black level per column in dB for manual gain: the FLOOR line of "WF?". */
#define WF_DEFAULT_FLOOR {33, 33, 34, 35, 37, 38, 35, 35, 35, 39}

static struct {
    bool active;
    /* Host settings, put back as soon as a host sends a command. */
    unsigned host_mhz, host_gain;
    burst_gain_mode_t host_mode;
    int host_filter;
    unsigned gain; /* kept while a host is connected */
    bool manual;
    int64_t bar_until; /* gain gauge on screen */
    unsigned palette, brightness, speed, failures, failed_total;
    int64_t frame_due;
    unsigned rows, frames, draw_us, last_captures, capture_us, analysis_us;
    struct {
        unsigned captures, clipped, calm;
        int peak;
        int64_t end;
    } agc;
    unsigned last_clipped;
    int last_peak;
    int64_t row_end, yield_at;
    wf_row_t row;
    wf_state_t state;
} wf = {.gain = WF_DEFAULT_MANUAL ? WF_DEFAULT_GAIN : WF_GAIN_START,
        .manual = WF_DEFAULT_MANUAL,
        .brightness = WF_DEFAULT_BRIGHTNESS,
        .speed = WF_DEFAULT_SPEED,
        .palette = WF_DEFAULT_PALETTE};

static const uint8_t wf_brightness[] = {12, 24, 48, 96};
#if CONFIG_ESP_SDR_WATERFALL_RING
static const uint16_t wf_row_ms[] = {30, 60, 150, 600}; /* averaging time */
#else
static const uint16_t wf_row_ms[] = {15, 30, 60, 120, 500};
#endif
#define WF_COUNT(a) (sizeof(a) / sizeof((a)[0]))
/* Rows at least this long scroll smoothly instead of jumping by whole LEDs. */
#define WF_SMOOTH_MS 60u
#if CONFIG_ESP_SDR_WATERFALL_RING
#define WF_FRAME_US 8000
#else
#define WF_FRAME_US 15000
#endif

static bool wf_smooth(void) {
#if CONFIG_ESP_SDR_WATERFALL_RING
    return true; /* pictures do not depend on rows */
#else
    return wf_row_ms[wf.speed] >= WF_SMOOTH_MS;
#endif
}

static void wf_draw(void) {
    wf_scroll_t scroll = {0};
    int64_t begin = esp_timer_get_time();
    if (wf.active && wf_smooth()) {
        int64_t length = wf_row_ms[wf.speed] * 1000, left = wf.row_end - begin;
        left = left < 0 ? 0 : left > length ? length : left;
        scroll.phase = (unsigned)((length - left) * 256 / length);
        wf_row_level(&wf.state, &wf.row, scroll.incoming);
    }
    unsigned maximum = gain_max(), bar = 0;
    if (wf.active && maximum && esp_timer_get_time() < wf.bar_until) bar = 1 + wf.gain * (WF_ROWS - 1) / maximum;
    wf_panel_show(&wf.state, &scroll, wf.palette, wf_brightness[wf.brightness], bar, !wf.manual);
    wf.draw_us = (unsigned)(esp_timer_get_time() - begin);
    wf.frames++;
}

static void wf_agc_reset(void) {
    memset(&wf.agc, 0, sizeof(wf.agc));
    wf.agc.end = esp_timer_get_time() + WF_AGC_US;
}

static void wf_next_row(void) {
    wf_row_reset(&wf.row);
    wf.row_end = esp_timer_get_time() + wf_row_ms[wf.speed] * 1000;
}

static void wf_init(void) {
    wf_panel_init();
    (void)wf_tables();
    /* Colour ramp for a moment: tells an LED problem from a radio problem. */
    for (unsigned y = 0; y < WF_ROWS; y++) memset(wf.state.level[y], 255 - y * 255 / (WF_ROWS - 1), WF_COLS);
#if CONFIG_ESP_SDR_WATERFALL_RING
    /* On the ring it also shows where the band starts and which way it goes. */
    for (unsigned c = 0; c < WF_COLS; c++) wf.state.level[0][c] = (uint8_t)(10 + c * 245 / (WF_COLS - 1));
#endif
    wf_draw();
    vTaskDelay(pdMS_TO_TICKS(700));
    memset(&wf.state, 0, sizeof(wf.state));
    if (wf.manual) {
        static const float floor[WF_COLS] = WF_DEFAULT_FLOOR;
        memcpy(wf.state.floor, floor, sizeof(floor));
        wf.state.floor_valid = wf.state.floor_hold = true;
    }
}

static void wf_resume(void) {
    wf.host_mhz = frequency_mhz;
    wf.host_mode = gain_mode;
    wf.host_gain = gain_code;
    wf.host_filter = rx_filter;
    frequency_mhz = WF_CENTER_MHZ;
    gain_mode = GAIN_MANUAL;
    gain_code = wf.gain;
    rx_filter = rx_bandwidth_dcap(RX_BANDWIDTH_MAX);
    rx_ready = false;
    if (!wf.manual) wf.state.floor_valid = false;
    wf.active = true;
    wf_agc_reset();
    wf_next_row();
}

/* Call before handling any host command. */
static void wf_suspend(void) {
    if (!wf.active) return;
    wf.active = false;
    frequency_mhz = wf.host_mhz;
    gain_mode = wf.host_mode;
    gain_code = wf.host_gain;
    rx_filter = wf.host_filter;
    rx_ready = false;
}

static void wf_analyze(const uint32_t *words) {
    float power[WF_COLS];
    int peak = wf_power(words, WF_BLOCKS, power);
    wf_row_add(&wf.row, power);
#if CONFIG_ESP_SDR_WATERFALL_RING
    wf_panel_capture(power, wf.state.floor_valid ? wf.state.floor : NULL, wf_row_ms[wf.speed]);
#endif
    wf.agc.captures++;
    if (peak >= WF_CLIP) wf.agc.clipped++;
    if (peak > wf.agc.peak) wf.agc.peak = peak;
}

/* Fixed gain keeps the noise floor comparable between captures, unlike the
 * packet AGC. Step down when clipping is frequent, creep back up after three
 * calm seconds. Independent of the row time. */
static void wf_adjust_gain(void) {
    unsigned gain = gain_code, calm = wf.agc.calm; /* gain_apply() may have clamped it */
    wf.last_clipped = wf.agc.clipped;
    wf.last_peak = wf.agc.peak;
    if (wf.agc.clipped * 10 > wf.agc.captures) {
        gain = gain > WF_GAIN_LOW + 3 ? gain - 3 : WF_GAIN_LOW;
        calm = 0;
    } else if (wf.agc.peak > 200) {
        calm = 0;
    } else if (++calm >= 30) {
        calm = 0;
        if (gain < WF_GAIN_AUTO_MAX && gain < gain_max()) gain++;
    }
    wf_agc_reset();
    wf.agc.calm = calm;
    if (wf.manual || gain_mode != GAIN_MANUAL) return;
    wf.gain = gain;
    if (gain == gain_code) return;
    gain_code = gain;
    gain_apply();
    wf_row_reset(&wf.row); /* do not mix captures of two gains */
    wf.state.floor_valid = false;
}

static void wf_step_gain(int step) {
    int gain = (int)gain_code + step, maximum = (int)gain_max();
    wf.gain = (unsigned)(gain < 0 ? 0 : gain > maximum ? maximum : gain);
    wf.manual = wf.state.floor_hold = true;
    gain_mode = GAIN_MANUAL;
    gain_code = wf.gain;
    gain_apply();
    wf_row_reset(&wf.row);
    wf_agc_reset();
}

static void wf_auto_gain(void) {
    wf.manual = wf.state.floor_hold = false;
    wf.state.floor_valid = false;
    wf.gain = gain_code = WF_GAIN_START;
    gain_mode = GAIN_MANUAL;
    gain_apply();
    wf_row_reset(&wf.row);
    wf_agc_reset();
}

static void wf_key_event(wf_key_t key, wf_event_t event) {
    if (key == WF_KEY_LEFT_TOP || key == WF_KEY_LEFT_BOTTOM) {
        if (event != WF_PRESS && event != WF_HOLD && event != WF_REPEAT) return;
        wf_step_gain(key == WF_KEY_LEFT_TOP ? (int)WF_GAIN_STEP : -(int)WF_GAIN_STEP);
        wf.bar_until = esp_timer_get_time() + 1500000;
    } else if (event == WF_CLICK) {
        if (key == WF_KEY_RIGHT_TOP)
            wf.brightness = (wf.brightness + 1) % WF_COUNT(wf_brightness);
        else
            wf.palette = (wf.palette + 1) % WF_PALETTES;
    } else if (event == WF_HOLD) {
        if (key == WF_KEY_RIGHT_TOP) {
            wf.speed = (wf.speed + 1) % WF_COUNT(wf_row_ms);
            wf_next_row();
        } else {
            wf_auto_gain();
            wf.bar_until = esp_timer_get_time() + 1500000;
        }
    } else
        return;
    wf_draw();
}

static void wf_handle_keys(void) {
    wf_event_t events[WF_KEYS];
    if (!wf_panel_keys(events)) return;
    for (unsigned k = 0; k < WF_KEYS; k++)
        if (events[k] != WF_NONE) wf_key_event(k, events[k]);
}

/* "WF?" reports the picture without disturbing it; follow it with RELEASE. */
static bool wf_command(const char *line) {
    char h[256], extra;
    unsigned key, event;
    /* Acts like a button, for checking the panel remotely. */
    if (sscanf(line, "WF KEY %u %u %c", &key, &event, &extra) == 2 && key < WF_KEYS && event <= WF_REPEAT) {
        if (wf.active) wf_key_event(key, event);
        reply(wf.active ? "OK\n" : "ERR waterfall_paused\n");
        return true;
    }
    if (strcmp(line, "WF?")) return false;
    snprintf(h, sizeof(h), "WF rows=%u captures=%u clipped=%u peak=%d gain=%u manual=%u agc=%u failed=%u light=%u ms=%u palette=%u capture_us=%u fft_us=%u frames=%u draw_us=%u\n", wf.rows,
             wf.last_captures, wf.last_clipped, wf.last_peak, wf.gain, wf.manual,
             wf.active && gain_mode == GAIN_HARDWARE, wf.failed_total, wf_brightness[wf.brightness], wf_row_ms[wf.speed],
             wf.palette, wf.capture_us, wf.analysis_us, wf.frames, wf.draw_us);
    reply(h);
    int used;
#if CONFIG_ESP_SDR_WATERFALL_RING
    used = snprintf(h, sizeof(h), "RING");
    for (unsigned c = 0; c < WF_COLS; c++) used += snprintf(h + used, sizeof(h) - used, " %u", wf_panel_level(c));
    snprintf(h + used, sizeof(h) - used, "\n");
    reply(h);
#endif
    used = snprintf(h, sizeof(h), "FLOOR");
    for (unsigned c = 0; c < WF_COLS; c++)
        used += snprintf(h + used, sizeof(h) - used, " %d", (int)lrintf(wf.state.floor[c]));
    snprintf(h + used, sizeof(h) - used, "\n");
    reply(h);
    for (unsigned y = 0; y < WF_ROWS; y++) {
        used = snprintf(h, sizeof(h), "ROW");
        for (unsigned c = 0; c < WF_COLS; c++)
            used += snprintf(h + used, sizeof(h) - used, " %u", wf.state.level[y][c]);
        snprintf(h + used, sizeof(h) - used, "\n");
        reply(h);
    }
    return true;
}

/* One capture, below 1 ms, so host commands are still noticed quickly. */
static void wf_poll(void) {
    if (!wf.active) wf_resume();
    wf_handle_keys();
    unsigned elapsed;
    quiet = true;
    int64_t begin = esp_timer_get_time();
    bool ok = acquire_iq(WF_BLOCKS * WF_FFT, 0, &elapsed);
    quiet = false;
    int64_t captured = esp_timer_get_time();
    if (ok) {
        wf.failures = 0;
        wf_analyze(IQ_BUFFER);
        wf.capture_us = (unsigned)(captured - begin);
        wf.analysis_us = (unsigned)(esp_timer_get_time() - captured);
    } else {
        rx_ready = false;
        wf.failed_total++;
        /* The manual gain did not latch: hardware AGC still gives a picture. */
        if (++wf.failures == 20) gain_mode = GAIN_HARDWARE;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    int64_t now = esp_timer_get_time();
    if (now >= wf.row_end) {
        wf_push_row(&wf.state, &wf.row, wf_row_ms[wf.speed] / 1000.0f);
        wf.rows++;
        wf.last_captures = wf.row.captures;
        wf_row_reset(&wf.row);
        /* Keep the pace, but do not try to catch up after a longer pause. */
        wf.row_end += wf_row_ms[wf.speed] * 1000;
        if (wf.row_end < now) wf.row_end = now + wf_row_ms[wf.speed] * 1000;
        if (!wf_smooth()) wf_draw();
    }
    if (wf_smooth() && now >= wf.frame_due) {
        wf_draw();
        wf.frame_due += WF_FRAME_US;
        if (wf.frame_due < now) wf.frame_due = now + WF_FRAME_US;
    }
    if (now >= wf.agc.end && wf.agc.captures) wf_adjust_gain();
    if (now >= wf.yield_at) {
        vTaskDelay(1);
        wf.yield_at = esp_timer_get_time() + 20000;
    }
}
