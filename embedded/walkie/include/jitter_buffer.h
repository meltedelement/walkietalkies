/** jitter_buffer.h - start playback only once enough packets are queued. */
#pragma once
#include <stdbool.h>
#include "common.h"

void jb_reset(void);

/* Call once per block. Returns true and fills pkt if a packet should be played
 * now; false means play silence. underrun is set once for each gap in the middle
 * of a talk, whatever the return value. */
bool jb_next(audio_packet_t *pkt, bool *underrun);
