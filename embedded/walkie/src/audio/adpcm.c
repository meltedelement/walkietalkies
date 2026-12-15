/**
 * adpcm.c - standard IMA ADPCM, 4 bits per sample, low nibble first.
 * Check the encoder against the one in stream.cpp (and listen.py's decoder)
 * with a recorded block before trusting it; replace it if they differ.
 */
#include "adpcm.h"

static const int16_t STEP_TABLE[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};

static const int8_t INDEX_TABLE[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static int clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Apply one 4-bit code to the state; returns the new sample. */
static int16_t step(adpcm_state_t *st, uint8_t code)
{
    int s = STEP_TABLE[st->index];
    int diff = s >> 3;
    if (code & 4) diff += s;
    if (code & 2) diff += s >> 1;
    if (code & 1) diff += s >> 2;
    int pred = st->predictor + ((code & 8) ? -diff : diff);
    st->predictor = (int16_t)clamp(pred, -32768, 32767);
    st->index = (uint8_t)clamp(st->index + INDEX_TABLE[code], 0, 88);
    return st->predictor;
}

static uint8_t encode_one(adpcm_state_t *st, int16_t sample)
{
    int s = STEP_TABLE[st->index];
    int diff = sample - st->predictor;
    uint8_t code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    if (diff >= s)      { code |= 4; diff -= s; }
    if (diff >= s >> 1) { code |= 2; diff -= s >> 1; }
    if (diff >= s >> 2) { code |= 1; }
    step(st, code);  /* keep encoder state identical to the decoder's */
    return code;
}

void adpcm_encode(adpcm_state_t *st, const int16_t *pcm, size_t n_samples, uint8_t *out)
{
    for (size_t i = 0; i < n_samples; i += 2) {
        uint8_t lo = encode_one(st, pcm[i]);
        uint8_t hi = encode_one(st, pcm[i + 1]);
        out[i / 2] = (uint8_t)(lo | (hi << 4));
    }
}

void adpcm_decode(adpcm_state_t *st, const uint8_t *in, size_t n_samples, int16_t *pcm)
{
    for (size_t i = 0; i < n_samples; i += 2) {
        pcm[i]     = step(st, in[i / 2] & 0x0F);
        pcm[i + 1] = step(st, in[i / 2] >> 4);
    }
}
