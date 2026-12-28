/* Host test: every frequency lands on its LED, and what the LEDs then show. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "ring_core.h"

static void capture(float power[WF_COLS], double mhz, double amplitude) {
    uint32_t words[12 * WF_FFT];
    for (unsigned j = 0; j < 12 * WF_FFT; j++) {
        double a = 2 * M_PI * (mhz - WF_CENTER_MHZ) / 80 * j;
        int i = (int)lrint(amplitude * cos(a)) + rand() % 9 - 4, q = (int)lrint(amplitude * sin(a)) + rand() % 9 - 4;
        words[j] = ((uint32_t)i & 1023) | ((uint32_t)-q & 1023) << 10;
    }
    (void)wf_power(words, 12, power);
}

int main(void) {
    /* 24 LEDs share 80 bins; noise must look the same on all of them. */
    float power[WF_COLS], quiet[WF_COLS] = {0};
    for (unsigned k = 0; k < 200; k++) {
        capture(power, 2442, 0);
        for (unsigned c = 0; c < WF_COLS; c++) quiet[c] += power[c] / 200;
    }
    for (unsigned c = 0; c < WF_COLS; c++) assert(fabsf(wf_db(quiet[c]) - wf_db(quiet[0])) < 1);

    for (float p = 1; p < 1e9f; p *= 1.013f) assert(fabsf(ring_db(p) - wf_db(p)) < .05f);
    assert(ring_db(0) == 0);

    /* A carrier on every MHz of the band. */
    for (int mhz = 2402; mhz < 2482; mhz++) {
        if (mhz == WF_CENTER_MHZ) continue; /* removed with the DC offset */
        capture(power, mhz, 200);
        unsigned best = 0;
        for (unsigned c = 1; c < WF_COLS; c++)
            if (power[c] > power[best]) best = c;
        assert(best == (unsigned)(mhz - 2402) * 24 / 80);
    }

    /* Busy around 2412 MHz, half as busy around 2462; one loud burst elsewhere
     * must not matter. A silent band stays dark. */
    wf_state_t s = {0};
    wf_row_t row = {0};
    for (unsigned k = 0; k < 100; k++) {
        capture(power, 2442, 0);
        wf_row_add(&row, power);
    }
    wf_push_row(&s, &row, .25f);
    ring_t r = {0};
    ring_add(&r, power, NULL, .01f);
    assert(!r.started);
    for (unsigned k = 0; k < 2000; k++) {
        capture(power, 2442, 0);
        ring_add(&r, power, s.floor, .005f);
        if (k % 12 == 0) ring_scale(&r);
    }
    for (unsigned c = 0; c < RING_LEDS; c++) assert(ring_level(&r, c) < 40);
    for (unsigned k = 0; k < 4000; k++) {
        bool one = k % 4 == 0, eleven = k % 8 == 1;
        capture(power, one ? 2413 : eleven ? 2463 : 2432, one || eleven ? 60 : k == 3000 ? 200 : 0);
        ring_add(&r, power, s.floor, .005f);
        if (k % 12 == 0) ring_scale(&r);
    }
    assert(ring_level(&r, 3) > 220 && ring_level(&r, 18) > 80 && ring_level(&r, 18) < 180);
    assert(ring_level(&r, 9) < 30 && ring_level(&r, 12) < 30);

    /* At the default brightness: off, red, yellow, white, never darker again. */
    wf_light_t c = ring_light(0, 24);
    assert(!c.r && !c.g && !c.b);
    c = ring_light(60, 24);
    assert(wf_pwm(c.r) >= 8 && !c.g && !c.b);
    c = ring_light(200, 24);
    assert(wf_pwm(c.r) == 24 && wf_pwm(c.g) > 16 && !c.b);
    c = ring_light(255, 24);
    assert(wf_pwm(c.r) == 24 && wf_pwm(c.g) == 24 && wf_pwm(c.b) == 24);
    for (unsigned l = 1; l < 256; l++) {
        wf_light_t a = ring_light(l - 1, 24), b = ring_light(l, 24);
        assert(b.r >= a.r && b.g >= a.g && b.b >= a.b && wf_pwm(b.r));
    }
    puts("ring ok");
    return 0;
}
