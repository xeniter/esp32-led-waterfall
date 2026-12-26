/* Host test: synthetic IQ words through the firmware's FFT and waterfall logic. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "waterfall_core.h"

static double noise(void) { /* unit variance */
    double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = rand() / (RAND_MAX + 1.0);
    return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}
static unsigned wf_gamma8(unsigned v, unsigned brightness) {
    return wf_pwm(wf_light(v, brightness));
}
/* Signal of the given width around mhz, packed like the C3 dump: I in bits
 * 0..9, inverted Q in bits 10..19 (measured, and what ESP-WebSDR undoes). */
static void capture(float power[WF_COLS], double mhz, double width, double amplitude, double rms) {
    uint32_t words[12 * WF_FFT];
    double tones[64];
    for (unsigned k = 0; k < 64; k++) tones[k] = 2 * M_PI * rand() / RAND_MAX;
    for (unsigned j = 0; j < 12 * WF_FFT; j++) {
        double i = rms * noise() + 6, q = rms * noise() - 4; /* with DC offset */
        for (unsigned k = 0; amplitude > 0 && k < 64; k++) {
            double hz = mhz - WF_CENTER_MHZ + width * ((k + .5) / 64 - .5);
            i += amplitude / 8 * cos(2 * M_PI * hz / 80 * j + tones[k]);
            q += amplitude / 8 * sin(2 * M_PI * hz / 80 * j + tones[k]);
        }
        int ii = i > 511 ? 511 : i < -512 ? -512 : (int)lrint(i), qq = q > 511 ? 511 : q < -511 ? -511 : (int)lrint(q);
        words[j] = ((uint32_t)ii & 1023) | ((uint32_t)-qq & 1023) << 10;
    }
    (void)wf_power(words, 12, power);
}

static double round_half_away(double v) {
    return v < 0 ? ceil(v - .5) : floor(v + .5);
}
/* Column powers of the fixed-point FFT against a floating-point DFT. */
static void check_fft(int amplitude) {
    uint32_t words[WF_FFT];
    for (unsigned round = 0; round < 50; round++) {
        double re[WF_FFT], im[WF_FFT], dr = 0, di = 0, want[WF_COLS] = {0};
        int peak = 0;
        for (unsigned j = 0; j < WF_FFT; j++) {
            int i = rand() % (2 * amplitude) - amplitude, q = rand() % (2 * amplitude) - amplitude;
            words[j] = ((uint32_t)i & 1023) | ((uint32_t)q & 1023) << 10;
            re[j] = i, im[j] = -q, dr += i, di += -q;
            if (abs(i) > peak) peak = abs(i);
            if (abs(q) > peak) peak = abs(q);
        }
        dr = round_half_away(dr / WF_FFT), di = round_half_away(di / WF_FFT);
        for (unsigned k = 0; k < WF_FFT; k++) {
            double xr = 0, xi = 0;
            for (unsigned j = 0; j < WF_FFT; j++) {
                double w = 4 * (1 - cos(2 * M_PI * j / WF_FFT)) / 8, a = -2 * M_PI * j * k / WF_FFT;
                xr += w * ((re[j] - dr) * cos(a) - (im[j] - di) * sin(a));
                xi += w * ((re[j] - dr) * sin(a) + (im[j] - di) * cos(a));
            }
            want[wf_column(k)] += (xr * xr + xi * xi) / 8;
        }
        float got[WF_COLS];
        assert(wf_power(words, 1, got) == peak);
        for (unsigned c = 0; c < WF_COLS; c++) assert(fabs(got[c] - want[c]) < 0.02 * want[c] + 4 * sqrt(want[c]) + 2);
    }
}
static void row(wf_state_t *s, double mhz, double width, double amplitude, unsigned every) {
    wf_row_t r;
    wf_row_reset(&r);
    for (unsigned k = 0; k < 40; k++) {
        float p[WF_COLS];
        capture(p, mhz, width, k % every ? 0 : amplitude, 12);
        wf_row_add(&r, p);
    }
    wf_push_row(s, &r, 0.1f);
}
static void show(const char *name, const wf_state_t *s) {
    printf("%-22s", name);
    for (unsigned c = 0; c < WF_COLS; c++) printf("%4u", s->level[0][c]);
    printf("\n");
}

int main(void) {
    unsigned bins[WF_COLS] = {0};
    for (unsigned b = 0; b < WF_FFT; b++) bins[wf_column(b)]++;
    for (unsigned c = 0; c < WF_COLS; c++) assert(bins[c] == 8);
    check_fft(3);
    check_fft(40);
    check_fft(512);

    wf_state_t s = {0};
    for (unsigned k = 0; k < 40; k++) row(&s, 0, 0, 0, 1);
    show("noise only", &s);
    for (unsigned y = 0; y < WF_ROWS; y++)
        for (unsigned c = 0; c < WF_COLS; c++) assert(s.level[y][c] < 20);

    /* A narrow signal in the middle of each column lights that column only. */
    for (unsigned c = 0; c < WF_COLS; c++) {
        row(&s, 2402 + 8 * c + 4, 1, 60, 10);
        show("1 MHz tone", &s);
        assert(s.level[0][c] > 80);
        for (unsigned o = 0; o < WF_COLS; o++)
            if (o != c) assert(s.level[0][o] < 40);
        assert(s.level[1][c] < 80 || c == 0 || s.level[1][c - 1] > 80); /* previous row moved down */
    }
    /* Wi-Fi channels 1, 6 and 11, 18 MHz occupied. */
    static const unsigned mhz[] = {2412, 2437, 2462};
    for (unsigned k = 0; k < 3; k++) {
        row(&s, mhz[k], 18, 100, 10);
        show(k == 0 ? "Wi-Fi channel 1" : k == 1 ? "Wi-Fi channel 6" : "Wi-Fi channel 11", &s);
        for (unsigned c = 0; c < WF_COLS; c++) {
            double low = 2402 + 8.0 * c, high = low + 8;
            if (low >= mhz[k] - 9 && high <= mhz[k] + 9) assert(s.level[0][c] > 80);
            if (low >= mhz[k] + 10 || high <= mhz[k] - 10) assert(s.level[0][c] < 40);
        }
    }
    /* A transmitter that never pauses must not fade into the noise floor. */
    wf_row_t r;
    wf_row_reset(&r);
    for (unsigned k = 0; k < 40; k++) {
        float p[WF_COLS];
        capture(p, 2430, 2, 100, 12);
        wf_row_add(&r, p);
    }
    for (unsigned k = 0; k < 20000; k++) wf_push_row(&s, &r, 0.1f);
    show("permanent carrier", &s);
    assert(s.level[0][3] > 80);

    /* LED order from the board layout: D1 top left, D20 below, D21 next column. */
    assert(wf_led_index(0, 0) == 0 && wf_led_index(0, 19) == 19 && wf_led_index(1, 0) == 20 && wf_led_index(9, 19) == 199);
    /* The panel's example encodes 0x20 as 88 88 e8 88 ... in transmission order GRB. */
    uint8_t wire[WF_LED_BYTES];
    wf_encode_led(wire, (wf_rgb_t){.r = 0x80, .g = 0x01, .b = 0xff});
    static const uint8_t want[] = {0x88, 0x88, 0x88, 0x8e, 0xe8, 0x88, 0x88, 0x88, 0xee, 0xee, 0xee, 0xee};
    assert(!memcmp(wire, want, sizeof(want)));
    for (unsigned p = 0; p < WF_PALETTES; p++) {
        wf_rgb_t off = wf_color(p, 0, 96), full = wf_color(p, 255, 96);
        assert(!off.r && !off.g && !off.b && full.g == 96);
        for (unsigned l = 0; l < 256; l++) assert(wf_color(p, l, 96).r <= 96);
    }
    /* Gamma: monotonic, mid grey well below half, weak signals stay visible. */
    for (unsigned v = 1; v < 256; v++) assert(wf_gamma8(v, 255) >= wf_gamma8(v - 1, 255));
    assert(wf_gamma8(255, 255) == 255 && wf_gamma8(255, 24) == 24 && wf_gamma8(0, 255) == 0);
    assert(wf_gamma8(128, 255) >= 54 && wf_gamma8(128, 255) <= 57);
    for (unsigned p = 0; p < WF_PALETTES; p++)
        for (unsigned l = 30; l < 256; l++) {
            wf_rgb_t c = wf_color(p, (uint8_t)l, 12);
            assert(c.r || c.g || c.b);
        }

    /* Subpixel scrolling: a line moves over two LEDs without changing its total
     * light, starts and ends on whole LEDs, and never gets brighter. */
    wf_light_t line = wf_color_light(0, 200, 96), dark = wf_color_light(0, 0, 96);
    wf_rgb_t full = wf_color(0, 200, 96);
    for (unsigned phase = 0; phase <= 256; phase++) {
        wf_rgb_t leaving = wf_mix(line, dark, phase), entering = wf_mix(dark, line, phase);
        assert(abs(leaving.r + entering.r - full.r) <= 1 && abs(leaving.g + entering.g - full.g) <= 1);
        assert(leaving.r <= full.r && entering.r <= full.r);
        if (phase == 0) assert(leaving.r == full.r && !entering.r);
        if (phase == 256) assert(!leaving.r && entering.r == full.r);
    }

    /* Held black level: 10 dB more gain must show as 10 dB more signal. */
    wf_state_t m = {0};
    for (unsigned c = 0; c < WF_COLS; c++) r.peak[c] = 1000, r.low[c] = 100;
    r.captures = 1;
    wf_push_row(&m, &r, 0.1f);
    unsigned before = m.level[0][0];
    m.floor_hold = true;
    for (unsigned c = 0; c < WF_COLS; c++) r.peak[c] *= 10, r.low[c] *= 10;
    for (unsigned k = 0; k < 100; k++) wf_push_row(&m, &r, 0.1f);
    assert(m.level[0][0] >= before + 78 && m.level[0][0] <= before + 81);

    /* Buttons: bounce ignored, click, and hold with repeat but no click. */
    wf_button_t b = {0};
    unsigned seen[5] = {0};
    for (unsigned k = 0; k < 20; k++) seen[wf_button(&b, k & 1)]++;
    assert(seen[WF_NONE] == 20);
    for (unsigned k = 0; k < 40; k++) seen[wf_button(&b, k < 20)]++;
    assert(seen[WF_PRESS] == 1 && seen[WF_CLICK] == 1 && !seen[WF_HOLD]);
    for (unsigned k = 0; k < 300; k++) seen[wf_button(&b, k < 250)]++;
    assert(seen[WF_PRESS] == 2 && seen[WF_CLICK] == 1 && seen[WF_HOLD] == 1 && seen[WF_REPEAT] == 3);
    puts("ok");
}
