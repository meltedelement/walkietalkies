/** playback_task.c - decodes received packets, applies volume and writes to the DAC. */
#include <string.h>
#include "common.h"
#include "config.h"
#include "audio.h"
#include "adpcm.h"
#include "dsp.h"
#include "jitter_buffer.h"
#include "speaker.h"
#include "stats.h"

static volatile uint8_t  s_volume = DEFAULT_VOLUME;
static volatile bool     s_muted;
static volatile uint32_t s_underruns;

void playback_set_volume(uint8_t vol) { s_volume = vol > MAX_VOLUME ? MAX_VOLUME : vol; }
void playback_set_mute(bool muted)    { s_muted = muted; }

/* Any gap in the sound: no packet in time, or no block ready for the speaker. */
uint32_t playback_underruns(void)     { return s_underruns + speaker_late_blocks(); }

void playback_task(void *arg)
{
    (void)arg;
    static int16_t pcm[SAMPLES_PER_BLOCK];
    static uint8_t dac[SAMPLES_PER_BLOCK];
    audio_packet_t pkt;

    speaker_init();
    jb_reset();

    /* Fill both speaker buffers with silence, so every block after is ready early. */
    memset(dac, DAC_SILENCE, sizeof(dac));
    speaker_write_block(dac);
    speaker_write_block(dac);

    for (;;) {
        timing_block_start(TIMING_PLAYBACK);

        bool underrun;
        if (jb_next(&pkt, &underrun)) {
            adpcm_state_t dec = { .predictor = pkt.predictor, .index = pkt.index };
            adpcm_decode(&dec, pkt.data, SAMPLES_PER_BLOCK, pcm);
            dsp_volume(pcm, s_muted ? 0 : s_volume);
        } else {
            memset(pcm, 0, sizeof(pcm));
        }
        if (underrun) s_underruns++;
        dsp_to_dac(pcm, dac);

        timing_block_end(TIMING_PLAYBACK);
        speaker_write_block(dac);  /* sleeps until a buffer is free: this sets the pace */
    }
}
