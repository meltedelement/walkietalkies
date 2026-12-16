/** mic.h - reads the mic in blocks at SAMPLE_RATE_HZ. */
#pragma once
#include <stdint.h>

/* Call from the task that will read the blocks. */
void mic_init(void);

/* Fill pcm with SAMPLES_PER_BLOCK raw readings (0-4095, DC offset included).
 * Sleeps until a block is ready. */
void mic_read_block(int16_t *pcm);

/* Blocks lost because the task fell too far behind. */
uint32_t mic_lost_blocks(void);
