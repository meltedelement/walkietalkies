/** dsp.h - sample processing. Each function works on one block of SAMPLES_PER_BLOCK. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Start zeroed. Keep it between blocks: the average carries on. */
typedef struct {
    int32_t sum;      /* running average x 2^DC_FILTER_SHIFT */
    bool    started;
} dc_filter_t;

/* Mic side */
void     dsp_remove_dc(dc_filter_t *f, int16_t *pcm);  /* silence becomes 0 */
void     dsp_gain(int16_t *pcm, int gain);             /* clips if too loud */
uint16_t dsp_peak(const int16_t *pcm);

/* Speaker side */
void dsp_volume(int16_t *pcm, int vol);                /* 0 to MAX_VOLUME */
void dsp_to_dac(const int16_t *pcm, uint8_t *out);     /* 0-255, silence = DAC_SILENCE */
