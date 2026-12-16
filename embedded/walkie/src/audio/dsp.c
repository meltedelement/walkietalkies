/** dsp.c - DC removal, gain, peak level, volume and 16-bit to 8-bit conversion. */
#include <stdlib.h>
#include "config.h"
#include "dsp.h"

#define DAC_STEP 256  /* 16-bit range / 8-bit range */

void dsp_remove_dc(dc_filter_t *f, int16_t *pcm)
{
    if (!f->started) {  /* start at the first reading, not at 0, to avoid a thump */
        f->sum = pcm[0] * (1 << DC_FILTER_SHIFT);
        f->started = true;
    }
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        int diff = pcm[i] - (f->sum >> DC_FILTER_SHIFT);
        f->sum += diff;  /* moves the average by diff / 2^DC_FILTER_SHIFT */
        pcm[i] = (int16_t)diff;
    }
}

void dsp_gain(int16_t *pcm, int gain)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        int v = pcm[i] * gain;  /* int: room for values too big for 16 bits */
        if (v > INT16_MAX) v = INT16_MAX;
        if (v < INT16_MIN) v = INT16_MIN;
        pcm[i] = (int16_t)v;
    }
}

uint16_t dsp_peak(const int16_t *pcm)
{
    int peak = 0;
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        int size = abs(pcm[i]);
        if (size > peak) peak = size;
    }
    return (uint16_t)peak;
}

void dsp_volume(int16_t *pcm, int vol)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        pcm[i] = (int16_t)(pcm[i] * vol / MAX_VOLUME);
    }
}

void dsp_to_dac(const int16_t *pcm, uint8_t *out)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        out[i] = (uint8_t)(pcm[i] / DAC_STEP + DAC_SILENCE);
    }
}
