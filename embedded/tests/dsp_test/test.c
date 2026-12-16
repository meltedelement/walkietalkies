/** test.c - checks dsp.c on a laptop with made-up samples. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "config.h"
#include "dsp.h"

#define MIC_REST     1850  /* made-up resting value */
#define PI           3.14159265358979
#define BLOCKS_PER_S (1000 / BLOCK_MS)

static int s_failed;

static void check(const char *name, int got, int low, int high)
{
    int ok = got >= low && got <= high;
    printf("%s  %-40s got %d, want %d to %d\n", ok ? "ok  " : "FAIL", name, got, low, high);
    if (!ok) s_failed++;
}

static void fill(int16_t *pcm, int value)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) pcm[i] = (int16_t)value;
}

/* Feed one second of a tone through the DC filter and return the last peak. */
static int tone_after_dc(int hz, int size)
{
    dc_filter_t f = {0};
    int16_t pcm[SAMPLES_PER_BLOCK];
    int n = 0, peak = 0;
    for (int b = 0; b < BLOCKS_PER_S; b++) {
        for (int i = 0; i < SAMPLES_PER_BLOCK; i++, n++) {
            pcm[i] = (int16_t)lround(MIC_REST + size * sin(2 * PI * hz * n / SAMPLE_RATE_HZ));
        }
        dsp_remove_dc(&f, pcm);
        if (b >= BLOCKS_PER_S / 2 && dsp_peak(pcm) > peak) peak = dsp_peak(pcm);
    }
    return peak;
}

int main(void)
{
    int16_t pcm[SAMPLES_PER_BLOCK];
    uint8_t dac[SAMPLES_PER_BLOCK];
    dc_filter_t f = {0};

    fill(pcm, MIC_REST);
    dsp_remove_dc(&f, pcm);
    check("silence becomes 0 from the first block", dsp_peak(pcm), 0, 0);

    for (int b = 0; b < BLOCKS_PER_S; b++) {
        fill(pcm, MIC_REST + 100);
        dsp_remove_dc(&f, pcm);
    }
    check("follows the offset when it drifts", dsp_peak(pcm), 0, 1);

    check("keeps a 300 Hz tone of 500", tone_after_dc(300, 500), 490, 510);
    check("mostly removes a 2 Hz wobble of 500", tone_after_dc(2, 500), 0, 110);

    fill(pcm, 250);
    dsp_gain(pcm, 16);
    check("gain: 250 x 16", pcm[0], 4000, 4000);
    dsp_volume(pcm, 6);
    check("volume: 4000 at 6 of 10", pcm[0], 2400, 2400);
    dsp_to_dac(pcm, dac);
    check("8-bit: 2400", dac[0], 137, 137);

    fill(pcm, 2500);
    dsp_gain(pcm, 16);
    check("too loud clips, does not wrap", pcm[0], INT16_MAX, INT16_MAX);
    dsp_to_dac(pcm, dac);
    check("8-bit: loudest up", dac[0], 255, 255);

    fill(pcm, -2500);
    dsp_gain(pcm, 16);
    check("too loud clips the other way", pcm[0], INT16_MIN, INT16_MIN);
    check("peak ignores the sign", dsp_peak(pcm), 32768, 32768);
    dsp_to_dac(pcm, dac);
    check("8-bit: loudest down", dac[0], 0, 0);

    dsp_volume(pcm, 0);
    dsp_to_dac(pcm, dac);
    check("volume 0 is silence", dac[0], DAC_SILENCE, DAC_SILENCE);

    printf("%s\n", s_failed ? "FAILED" : "all passed");
    return s_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
