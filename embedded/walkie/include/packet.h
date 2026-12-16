/** packet.h - Radio role. Helpers around audio_packet_t (common.h). */
#pragma once
#include "common.h"
#include "adpcm.h"

/* Fill `pkt` with one 20 ms block of a 1 kHz test tone, ADPCM-encoded, carrying
 * sequence number `seq`. `enc` is the encoder state: keep one per sender and
 * pass it every time. For testing the link before Audio's capture task is ready. */
void packet_make_tone(audio_packet_t *pkt, adpcm_state_t *enc, uint16_t seq);
