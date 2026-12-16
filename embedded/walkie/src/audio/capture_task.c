/** capture_task.c - reads mic samples, ADPCM-encodes them and queues packets. */
#include "common.h"
#include "config.h"
#include "audio.h"
#include "adpcm.h"
#include "dsp.h"
#include "mic.h"
#include "stats.h"

static volatile bool     s_tx_enabled;
static volatile uint16_t s_level;
static volatile uint32_t s_overruns;

void     capture_set_tx(bool enabled) { s_tx_enabled = enabled; }
uint16_t capture_level(void)          { return s_level; }

/* Any lost mic audio: dropped at a full TX queue, or never read in time. */
uint32_t capture_overruns(void)       { return s_overruns + mic_lost_blocks(); }

void capture_task(void *arg)
{
    (void)arg;
    static int16_t pcm[SAMPLES_PER_BLOCK];
    audio_packet_t pkt = {0};
    dc_filter_t dc = {0};
    adpcm_state_t enc = {0};
    uint16_t seq = 0;

    mic_init();

    for (;;) {
        mic_read_block(pcm);  /* sleeps until a frame is ready: this sets the pace */
        timing_block_start(TIMING_CAPTURE);

        dsp_remove_dc(&dc, pcm);
        dsp_gain(pcm, MIC_GAIN);
        s_level = dsp_peak(pcm);

        if (s_tx_enabled) {
            pkt.seq       = seq++;
            pkt.predictor = enc.predictor;  /* so each packet decodes alone */
            pkt.index     = enc.index;
            adpcm_encode(&enc, pcm, SAMPLES_PER_BLOCK, pkt.data);

            if (xQueueSend(g_tx_queue, &pkt, 0) != pdTRUE) {
                s_overruns++;  /* queue full: drop, don't block */
            }
        }

        timing_block_end(TIMING_CAPTURE);
    }
}
