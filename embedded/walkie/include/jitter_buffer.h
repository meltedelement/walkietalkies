/** jitter_buffer.h - start playback only once enough packets are queued. */
#pragma once
#include <stdbool.h>
#include "common.h"

void jb_reset(void);
/* Returns true and fills pkt if a packet should be played now;
 * false means play silence (still priming, or an underrun). */
bool jb_next(audio_packet_t *pkt, bool *underrun);
