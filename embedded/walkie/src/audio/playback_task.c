/** playback_task.c - decodes received packets, applies volume and writes to the DAC. */
#include <string.h>
#include "common.h"
#include "config.h"
#include "pins.h"
#include "audio.h"
#include "adpcm.h"
#include "jitter_buffer.h"
#include "stats.h"

static volatile uint8_t  s_volume = DEFAULT_VOLUME;
static volatile bool     s_muted;
static volatile uint32_t s_underruns;

void     playback_set_volume(uint8_t vol) { s_volume = vol > MAX_VOLUME ? MAX_VOLUME : vol; }
void     playback_set_mute(bool muted)    { s_muted = muted; }
uint32_t playback_underruns(void)         { return s_underruns; }

/* Stubs: DAC setup and output. */
static void dac_init(void) {}

static void dac_write_block(const int16_t *pcm)
{
    (void)pcm;
}

static void apply_volume(int16_t *pcm)
{
    int vol = s_muted ? 0 : s_volume;
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        pcm[i] = (int16_t)((pcm[i] * vol) / MAX_VOLUME);
    }
}

void playback_task(void *arg)
{
    (void)arg;
    static int16_t pcm[SAMPLES_PER_BLOCK];
    audio_packet_t pkt;

    dac_init();
    jb_reset();

    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(BLOCK_MS));
        timing_block_start(TIMING_PLAYBACK);

        bool underrun = false;
        if (jb_next(&pkt, &underrun)) {
            adpcm_state_t dec = { .predictor = pkt.predictor, .index = pkt.index };
            adpcm_decode(&dec, pkt.data, SAMPLES_PER_BLOCK, pcm);
            apply_volume(pcm);
        } else {
            memset(pcm, 0, sizeof(pcm));
            if (underrun) s_underruns++;
        }
        dac_write_block(pcm);

        timing_block_end(TIMING_PLAYBACK);
    }
}
