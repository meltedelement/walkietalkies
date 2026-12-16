/** capture_task.c - reads mic samples, ADPCM-encodes them and queues packets. */
#include <stdlib.h>
#include "common.h"
#include "config.h"
#include "pins.h"
#include "audio.h"
#include "adpcm.h"
#include "stats.h"

static volatile bool     s_tx_enabled;
static volatile uint16_t s_level;
static volatile uint32_t s_overruns;

void     capture_set_tx(bool enabled) { s_tx_enabled = enabled; }
uint16_t capture_level(void)          { return s_level; }
uint32_t capture_overruns(void)       { return s_overruns; }

/* Stub: fills silence. */
static void read_block(int16_t *pcm)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        pcm[i] = 0;
    }
}

/* Stub: DC removal. */
static void remove_dc(int16_t *pcm)
{
    (void)pcm;
}

static uint16_t peak(const int16_t *pcm)
{
    int p = 0;
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        int a = abs(pcm[i]);
        if (a > p) p = a;
    }
    return (uint16_t)p;
}

void capture_task(void *arg)
{
    (void)arg;
    static int16_t pcm[SAMPLES_PER_BLOCK];
    audio_packet_t pkt = {0};
    adpcm_state_t enc = {0};
    uint16_t seq = 0;

    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(BLOCK_MS));
        timing_block_start(TIMING_CAPTURE);

        read_block(pcm);
        remove_dc(pcm);
        s_level = peak(pcm);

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
