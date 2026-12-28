/* Live spectrum on a ring of 24 LEDs, without hardware dependencies: the band
 * 2402..2482 MHz goes once around, starting at the LED next to DI. */
#pragma once
#define WF_COLS 24u /* 80 bins of 1 MHz: three or four per LED */
#define WF_ROWS 2u  /* only for the noise floor and the start picture */
#include "waterfall_core.h"

#define RING_LEDS WF_COLS

#define RING_DB_BLACK 6.0f  /* above the noise floor */
#define RING_DB_RANGE 30.0f
#define RING_TOP_MIN  0.05f /* less than this never gets full colour */

/* The average strength, not the peak: in a crowded place something loud passes
 * everywhere within a moment, but only the busy channels have a high average. */
typedef struct {
    float mean[RING_LEDS]; /* 0..1, moving average */
    float low, top;        /* what is shown dark and in full colour */
    bool started;
} ring_t;

/* Like wf_db() within 0.05 dB for powers from 1 up. The C3 has no FPU, and 24
 * calls of log10f() would take almost as long as the FFTs. */
static inline float ring_db(float power) {
    uint32_t bits;
    if (power < 1) return 0;
    memcpy(&bits, &power, sizeof(bits));
    uint32_t m = bits >> 8 & 0x7fff; /* mantissa, Q15 */
    uint32_t log2 = (bits >> 8) - (127u << 15) + ((m * (32768 - m) >> 15) * 11272 >> 15);
    return (float)log2 * (3.0103f / 32768.0f);
}

/* One capture; `share` is its weight in the moving average. */
static inline void ring_add(ring_t *r, const float power[WF_COLS], const float *floor, float share) {
    if (!floor) return;
    for (unsigned c = 0; c < RING_LEDS; c++) {
        float x = (ring_db(power[c]) - floor[c] - RING_DB_BLACK) * (1 / RING_DB_RANGE);
        r->mean[c] += ((x <= 0 ? 0 : x >= 1 ? 1 : x) - r->mean[c]) * share;
    }
    r->started = true;
}

/* Follow the usual quietest and busiest LED, so that short extremes do not dim
 * the rest. Call once per picture. */
static inline void ring_scale(ring_t *r) {
    float low = r->mean[0], top = r->mean[0];
    for (unsigned c = 1; c < RING_LEDS; c++) {
        if (r->mean[c] < low) low = r->mean[c];
        if (r->mean[c] > top) top = r->mean[c];
    }
    low *= 0.8f;
    r->low += (low - r->low) * 0.015f;
    r->top += (top - r->top) * 0.015f;
}

static inline uint8_t ring_level(const ring_t *r, unsigned led) {
    float top = r->top > RING_TOP_MIN ? r->top : RING_TOP_MIN, x = (r->mean[led] - r->low) / (top - r->low);
    return x <= 0 ? 0 : x >= 1 ? 255 : (uint8_t)(x * 255.0f + 0.5f);
}

/* Off, red, orange, yellow, white. Linear on purpose: at some 20 PWM steps a
 * gamma curve leaves only red. */
static inline wf_light_t ring_light(unsigned level, unsigned brightness) {
    if (!level) return (wf_light_t){0, 0, 0};
    const float x = (float)level / 255.0f, full = (float)brightness * 256.0f;
    float red = 0.06f + 1.9f * x, green = (x - 0.3f) * 1.6f, blue = (x - 0.8f) * 5.0f;
    red = red > 1 ? 1 : red;
    green = green < 0 ? 0 : green > 1 ? 1 : green;
    blue = blue < 0 ? 0 : blue > 1 ? 1 : blue;
    return (wf_light_t){(uint16_t)(red * full), (uint16_t)(green * full), (uint16_t)(blue * full)};
}
