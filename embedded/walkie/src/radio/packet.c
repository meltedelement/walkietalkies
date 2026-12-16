/**
 * packet.c - Radio role. Helpers around audio_packet_t (common.h).
 * A synthetic tone packet generator, so the radio can be tested before Audio's
 * capture task is ready (tests/espnow_ping, and any later fake-TX task).
 */
#include "config.h"
#include "packet.h"

/* One cycle of a 1 kHz tone at 16 kHz is 16 samples, so a 320-sample block is
 * exactly 20 cycles and every block starts at the same phase. */
#define TONE_CYCLE 16
_Static_assert(SAMPLES_PER_BLOCK % TONE_CYCLE == 0, "block must hold whole tone cycles");

static const int16_t TONE[TONE_CYCLE] = {   /* 8000 * sin(2*pi*k/16) */
        0,  3062,  5657,  7391,  8000,  7391,  5657,  3062,
        0, -3062, -5657, -7391, -8000, -7391, -5657, -3062,
};

void packet_make_tone(audio_packet_t *pkt, adpcm_state_t *enc, uint16_t seq)
{
    int16_t pcm[SAMPLES_PER_BLOCK];
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) pcm[i] = TONE[i % TONE_CYCLE];

    pkt->seq       = seq;
    pkt->predictor = enc->predictor;   /* state at packet start: the packet decodes alone */
    pkt->index     = enc->index;
    pkt->channel   = DEFAULT_CHANNEL;  /* the radio task stamps the live channel on send */
    adpcm_encode(enc, pcm, SAMPLES_PER_BLOCK, pkt->data);
}
