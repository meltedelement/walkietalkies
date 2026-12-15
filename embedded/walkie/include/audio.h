/** audio.h - Audio role: capture, playback, jitter buffer. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

void capture_task(void *arg);
void playback_task(void *arg);

/* Called by the control task. Plain flags: written by one task, read by another. */
void capture_set_tx(bool enabled);
void playback_set_volume(uint8_t vol);  /* 0-10 */
void playback_set_mute(bool muted);

/* Counters for the status line */
uint16_t capture_level(void);
uint32_t capture_overruns(void);
uint32_t playback_underruns(void);
