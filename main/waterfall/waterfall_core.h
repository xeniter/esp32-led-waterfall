/* Waterfall logic without hardware dependencies, so it also runs in host tests.
 *
 * One capture at 80 MS/s centred on 2442 MHz spans 2402..2482 MHz. An 80-point
 * FFT gives 1 MHz bins, so every 8 MHz column of the panel is eight bins. */
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifndef WF_COLS /* ring_core.h has its own */
#define WF_COLS 10u
#define WF_ROWS 20u
#endif
#define WF_LEDS       (WF_COLS * WF_ROWS)
#define WF_FFT        80u
#define WF_CENTER_MHZ 2442u

/* Signal range shown, in dB above the noise floor of the column. */
#define WF_DB_BLACK 4.0f
#define WF_DB_FULL  36.0f
/* A column that is never quiet may sit this far above the median floor, so a
 * permanent transmitter stays visible instead of becoming the new "noise". */
#define WF_FLOOR_SPREAD 6.0f
#define WF_FLOOR_RISE   0.2f /* dB per second */

/* Dump words hold I in bits 0..9 and inverted Q in bits 10..19. Without the
 * sign change the spectrum would be mirrored around the centre frequency. */
static inline void wf_sample(uint32_t word, int32_t *i, int32_t *q) {
    *i = (int32_t)(word << 22) >> 22;
    *q = -((int32_t)(word << 12) >> 22);
}

/* Column of an FFT bin in natural order. */
static inline unsigned wf_column(unsigned bin) {
    return (bin + WF_FFT / 2) % WF_FFT * WF_COLS / WF_FFT;
}

typedef struct {
    int32_t r, i;
} wf_complex_t;

/* Q12 constants. Inputs are at most 13 bits plus sign and the Hann window
 * halves the sum, so no product below exceeds 32 bits. */
#define WF_Q12(x)       ((int32_t)((x) * 4096.0 + ((x) < 0 ? -0.5 : 0.5)))
#define WF_ROUND_Q12(x) (((x) + 2048) >> 12)

static inline __attribute__((always_inline)) void wf_dft5(wf_complex_t *out, const wf_complex_t *x) {
    const int32_t c1 = WF_Q12(0.30901699), c2 = WF_Q12(-0.80901699);
    const int32_t s1 = WF_Q12(0.95105652), s2 = WF_Q12(0.58778525);
    int32_t pr = x[1].r + x[4].r, pi = x[1].i + x[4].i, mr = x[1].r - x[4].r, mi = x[1].i - x[4].i;
    int32_t qr = x[2].r + x[3].r, qi = x[2].i + x[3].i, nr = x[2].r - x[3].r, ni = x[2].i - x[3].i;
    int32_t ar = x[0].r + WF_ROUND_Q12(c1 * pr + c2 * qr), ai = x[0].i + WF_ROUND_Q12(c1 * pi + c2 * qi);
    int32_t br = x[0].r + WF_ROUND_Q12(c2 * pr + c1 * qr), bi = x[0].i + WF_ROUND_Q12(c2 * pi + c1 * qi);
    int32_t ur = WF_ROUND_Q12(s1 * mr + s2 * nr), ui = WF_ROUND_Q12(s1 * mi + s2 * ni);
    int32_t vr = WF_ROUND_Q12(s2 * mr - s1 * nr), vi = WF_ROUND_Q12(s2 * mi - s1 * ni);
    out[0] = (wf_complex_t){x[0].r + pr + qr, x[0].i + pi + qi};
    out[1] = (wf_complex_t){ar + ui, ai - ur};
    out[2] = (wf_complex_t){br + vi, bi - vr};
    out[3] = (wf_complex_t){br - vi, bi + vr};
    out[4] = (wf_complex_t){ar - ui, ai + ur};
}

/* Four-point DFT of x[0], x[step], x[2 step], x[3 step]. */
static inline __attribute__((always_inline)) void wf_dft4(wf_complex_t out[4], const wf_complex_t *x, unsigned step) {
    wf_complex_t a = x[0], b = x[step], c = x[2 * step], d = x[3 * step];
    int32_t pr = a.r + c.r, pi = a.i + c.i, mr = a.r - c.r, mi = a.i - c.i;
    int32_t qr = b.r + d.r, qi = b.i + d.i, nr = b.r - d.r, ni = b.i - d.i;
    out[0] = (wf_complex_t){pr + qr, pi + qi};
    out[1] = (wf_complex_t){mr + ni, mi - nr};
    out[2] = (wf_complex_t){pr - qr, pi - qi};
    out[3] = (wf_complex_t){mr - ni, mi + nr};
}

typedef struct {
    bool ready;
    int16_t window[WF_FFT];   /* Hann, Q12 */
    uint8_t input[16][5];     /* sample order of the 5 x 16 prime-factor FFT */
    uint8_t column[5][16];    /* display column of its output order */
    uint8_t bins[WF_COLS];    /* FFT bins per display column */
    wf_complex_t twiddle[16]; /* W16^(m n) at [4 m + n], Q12 */
} wf_tables_t;

static inline const wf_tables_t *wf_tables(void) {
    static wf_tables_t t;
    if (t.ready) return &t;
    const float turn = 6.28318531f;
    for (unsigned j = 0; j < WF_FFT; j++) t.window[j] = (int16_t)lrintf(2048.0f * (1 - cosf(turn * (float)j / WF_FFT)));
    for (unsigned b = 0; b < 16; b++)
        for (unsigned a = 0; a < 5; a++) {
            t.input[b][a] = (uint8_t)((16 * a + 5 * b) % WF_FFT);
            t.column[a][b] = (uint8_t)wf_column((16 * a + 65 * b) % WF_FFT);
            t.bins[t.column[a][b]]++;
        }
    for (unsigned m = 0; m < 4; m++)
        for (unsigned n = 0; n < 4; n++) {
            float angle = turn * (float)(m * n) / 16;
            t.twiddle[4 * m + n] = (wf_complex_t){lrintf(4096.0f * cosf(angle)), -lrintf(4096.0f * sinf(angle))};
        }
    t.ready = true;
    return &t;
}

/* Mean power per column over `blocks` FFTs; returns the largest |I| or |Q|.
 * 5 and 16 have no common factor, so the two FFT stages need no twiddles in
 * between (Good-Thomas). */
static inline int wf_power(const uint32_t *words, unsigned blocks, float power[WF_COLS]) {
    const wf_tables_t *t = wf_tables();
    const int count = (int)(blocks * WF_FFT);
    int32_t dc_i = 0, dc_q = 0, high = 0, low = 0;
    for (int j = 0; j < count; j++) {
        int32_t i, q;
        wf_sample(words[j], &i, &q);
        dc_i += i;
        dc_q += q;
        if (i > high) high = i;
        if (q > high) high = q;
        if (i < low) low = i;
        if (q < low) low = q;
    }
    /* LO leakage is constant within a capture: subtracting it leaves no blind
     * spot in the middle of the band. */
    dc_i = (dc_i + (dc_i < 0 ? -count / 2 : count / 2)) / count;
    dc_q = (dc_q + (dc_q < 0 ? -count / 2 : count / 2)) / count;
    uint64_t sum[WF_COLS] = {0};
    for (unsigned block = 0; block < blocks; block++, words += WF_FFT) {
        wf_complex_t mid[5][16];
        for (unsigned b = 0; b < 16; b++) {
            wf_complex_t x[5], y[5];
            for (unsigned a = 0; a < 5; a++) {
                unsigned at = t->input[b][a];
                wf_sample(words[at], &x[a].r, &x[a].i);
                x[a].r = ((x[a].r - dc_i) * t->window[at]) >> 9;
                x[a].i = ((x[a].i - dc_q) * t->window[at]) >> 9;
            }
            wf_dft5(y, x);
            for (unsigned a = 0; a < 5; a++) mid[a][b] = y[a];
        }
        for (unsigned a = 0; a < 5; a++) {
            wf_complex_t z[16], y[4];
            for (unsigned n = 0; n < 4; n++) {
                wf_dft4(y, &mid[a][n], 4);
                z[n] = y[0];
                for (unsigned m = 1; m < 4; m++) {
                    wf_complex_t w = t->twiddle[4 * m + n];
                    z[4 * m + n].r = n ? WF_ROUND_Q12(y[m].r * w.r - y[m].i * w.i) : y[m].r;
                    z[4 * m + n].i = n ? WF_ROUND_Q12(y[m].r * w.i + y[m].i * w.r) : y[m].i;
                }
            }
            for (unsigned m = 0; m < 4; m++) {
                wf_dft4(y, &z[4 * m], 1);
                for (unsigned n = 0; n < 4; n++) {
                    int32_t re = (y[n].r + 4) >> 3, im = (y[n].i + 4) >> 3;
                    sum[t->column[a][m + 4 * n]] += (uint32_t)re * (uint32_t)re + (uint32_t)im * (uint32_t)im;
                }
            }
        }
    }
    for (unsigned c = 0; c < WF_COLS; c++) power[c] = (float)sum[c] / (float)(blocks * t->bins[c]);
    return high > -low ? high : -low;
}

/* Loudest and quietest capture of the row that is being collected. */
typedef struct {
    float peak[WF_COLS], low[WF_COLS];
    unsigned captures;
} wf_row_t;

static inline void wf_row_reset(wf_row_t *r) {
    memset(r, 0, sizeof(*r));
}

static inline void wf_row_add(wf_row_t *r, const float power[WF_COLS]) {
    for (unsigned c = 0; c < WF_COLS; c++) {
        if (!r->captures || power[c] > r->peak[c]) r->peak[c] = power[c];
        if (!r->captures || power[c] < r->low[c]) r->low[c] = power[c];
    }
    r->captures++;
}

typedef struct {
    uint8_t level[WF_ROWS][WF_COLS]; /* row 0 is the newest and drawn on top */
    float floor[WF_COLS];
    bool floor_valid;
    bool floor_hold; /* manual gain: keep the black level so gain changes show */
} wf_state_t;

static inline float wf_db(float power) {
    return 10.0f * log10f(power > 0.01f ? power : 0.01f);
}

static inline float wf_median(const float in[WF_COLS]) {
    float v[WF_COLS];
    memcpy(v, in, sizeof(v));
    for (unsigned i = 1; i < WF_COLS; i++)
        for (unsigned j = i; j && v[j - 1] > v[j]; j--) {
            float t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
    return (v[WF_COLS / 2 - 1] + v[WF_COLS / 2]) / 2;
}

static inline void wf_track_floor(wf_state_t *s, const wf_row_t *r, float seconds) {
    for (unsigned c = 0; c < WF_COLS; c++) {
        float low = wf_db(r->low[c]);
        if (!s->floor_valid)
            s->floor[c] = low;
        else if (low < s->floor[c])
            s->floor[c] += (low - s->floor[c]) * 0.3f;
        else
            s->floor[c] += WF_FLOOR_RISE * seconds;
    }
    s->floor_valid = true;
    float limit = wf_median(s->floor) + WF_FLOOR_SPREAD;
    for (unsigned c = 0; c < WF_COLS; c++)
        if (s->floor[c] > limit) s->floor[c] = limit;
}

/* Also used for the row still being collected; black until there is a floor. */
static inline void wf_row_level(const wf_state_t *s, const wf_row_t *r, uint8_t level[WF_COLS]) {
    for (unsigned c = 0; c < WF_COLS; c++) {
        float x = 0;
        if (s->floor_valid && r->captures)
            x = (wf_db(r->peak[c]) - s->floor[c] - WF_DB_BLACK) / (WF_DB_FULL - WF_DB_BLACK);
        level[c] = x <= 0 ? 0 : x >= 1 ? 255 : (uint8_t)(x * 255.0f + 0.5f);
    }
}

static inline void wf_push_row(wf_state_t *s, const wf_row_t *r, float seconds) {
    if (!r->captures) return;
    if (!s->floor_hold || !s->floor_valid) wf_track_floor(s, r, seconds);
    memmove(s->level[1], s->level[0], (WF_ROWS - 1) * WF_COLS);
    wf_row_level(s, r, s->level[0]);
}

typedef struct {
    uint8_t r, g, b;
} wf_rgb_t;

/* WS2812 brightness is linear in the PWM value, the eye is not. Colours are
 * mixed as perceived values and converted to light output here. */
#define WF_GAMMA 2.2f
/* Light output in 1/256 PWM steps. */
static inline uint16_t wf_light(unsigned value, unsigned brightness) {
    static uint16_t table[256];
    if (!table[255])
        for (unsigned v = 0; v < 256; v++) table[v] = (uint16_t)lrintf(powf((float)v / 255.0f, WF_GAMMA) * 65535.0f);
    return (uint16_t)((table[value] * brightness + 128u) >> 8);
}
static inline uint8_t wf_pwm(unsigned light) {
    return (uint8_t)((light + 128u) >> 8);
}

/* Colour as light output, ready for mixing. */
typedef struct {
    uint16_t r, g, b;
} wf_light_t;

#define WF_PALETTES 3u
static inline wf_light_t wf_color_light(unsigned palette, uint8_t level, unsigned brightness) {
    static const uint8_t stops[WF_PALETTES][6][4] = { /* level, r, g, b */
        {{0, 0, 0, 0}, {50, 0, 0, 190}, {110, 0, 190, 170}, {170, 230, 200, 0}, {220, 255, 40, 0}, {255, 255, 255, 255}},
        {{0, 0, 0, 0}, {60, 110, 0, 0}, {120, 220, 40, 0}, {180, 255, 130, 0}, {225, 255, 200, 60}, {255, 255, 255, 255}},
        {{0, 0, 0, 0}, {60, 0, 80, 0}, {120, 0, 140, 0}, {180, 0, 205, 0}, {225, 0, 255, 0}, {255, 200, 255, 200}},
    };
    unsigned i = 1, strongest = 0;
    while (stops[palette][i][0] < level) i++;
    const uint8_t *from = stops[palette][i - 1], *to = stops[palette][i];
    int span = to[0] - from[0], x = level - from[0];
    uint8_t mixed[3];
    uint16_t out[3];
    for (unsigned k = 0; k < 3; k++) {
        mixed[k] = (uint8_t)((from[k + 1] * (span - x) + to[k + 1] * x) / span);
        out[k] = wf_light(mixed[k], brightness);
        if (mixed[k] > mixed[strongest]) strongest = k;
    }
    /* A dim panel has few PWM steps: do not let gamma swallow weak signals. */
    if (out[strongest] < 256 && mixed[strongest] >= 32) out[strongest] = 256;
    return (wf_light_t){out[0], out[1], out[2]};
}

/* Subpixel scrolling: `phase` / 256 of the LED already shows the next row. */
static inline wf_rgb_t wf_mix(wf_light_t now, wf_light_t next, unsigned phase) {
    const unsigned keep = 256 - phase;
    return (wf_rgb_t){wf_pwm((now.r * keep + next.r * phase) >> 8), wf_pwm((now.g * keep + next.g * phase) >> 8),
                      wf_pwm((now.b * keep + next.b * phase) >> 8)};
}
static inline wf_rgb_t wf_color(unsigned palette, uint8_t level, unsigned brightness) {
    wf_light_t c = wf_color_light(palette, level, brightness);
    return wf_mix(c, c, 0);
}

/* Button timing. Feed the raw state every 5 ms; returns the event, if any. */
typedef enum { WF_NONE, WF_PRESS, WF_CLICK, WF_HOLD, WF_REPEAT } wf_event_t;
typedef struct {
    uint8_t history;
    bool down;
    unsigned ticks;
} wf_button_t;
#define WF_HOLD_TICKS   120u /* 600 ms */
#define WF_REPEAT_TICKS 40u  /* 200 ms */

static inline wf_event_t wf_button(wf_button_t *b, bool pressed) {
    b->history = (uint8_t)(b->history << 1 | pressed);
    if (!b->down) {
        if ((b->history & 0x0f) != 0x0f) return WF_NONE;
        b->down = true;
        b->ticks = 0;
        return WF_PRESS;
    }
    if (!(b->history & 0x0f)) {
        b->down = false;
        return b->ticks < WF_HOLD_TICKS ? WF_CLICK : WF_NONE;
    }
    if (++b->ticks == WF_HOLD_TICKS) return WF_HOLD;
    if (b->ticks == WF_HOLD_TICKS + WF_REPEAT_TICKS) {
        b->ticks = WF_HOLD_TICKS;
        return WF_REPEAT;
    }
    return WF_NONE;
}

/* The panel's string runs down column 0, then down column 1, and so on. */
static inline unsigned wf_led_index(unsigned x, unsigned y) {
    return x * WF_ROWS + y;
}

/* WS2812 over SPI at 3.2 MHz: every LED bit becomes four SPI bits, 1000 or
 * 1110. This is the timing the panel's own example firmware uses. */
#define WF_LED_BYTES 12u
static inline void wf_encode_led(uint8_t out[WF_LED_BYTES], wf_rgb_t c) {
    uint32_t grb = (uint32_t)c.g << 16 | (uint32_t)c.r << 8 | c.b;
    for (unsigned i = 0; i < WF_LED_BYTES; i++, grb <<= 2)
        out[i] = (uint8_t)((grb & 0x800000u ? 0xe0 : 0x80) | (grb & 0x400000u ? 0x0e : 0x08));
}
