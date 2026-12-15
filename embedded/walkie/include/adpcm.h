/** adpcm.h - IMA ADPCM, 4 bits per sample, low nibble first. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int16_t predictor;
    uint8_t index;
} adpcm_state_t;

/* n_samples must be even. out must hold n_samples / 2 bytes. */
void adpcm_encode(adpcm_state_t *st, const int16_t *pcm, size_t n_samples, uint8_t *out);
/* in holds n_samples / 2 bytes. */
void adpcm_decode(adpcm_state_t *st, const uint8_t *in, size_t n_samples, int16_t *pcm);
