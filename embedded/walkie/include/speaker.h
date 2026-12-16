/** speaker.h - plays 8-bit blocks on the DAC at SAMPLE_RATE_HZ. */
#pragma once
#include <stdint.h>

/* Call from the task that will write the blocks. */
void speaker_init(void);

/* Queue one block. Sleeps until a buffer is free. */
void speaker_write_block(const uint8_t *samples);

/* Blocks played as silence because no buffer was ready. */
uint32_t speaker_late_blocks(void);
