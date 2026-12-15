/**
 * capture_task.c - Audio role.
 * Every 20 ms: take one block of mic samples, remove DC, ADPCM-encode,
 * push to the TX queue (never blocking). Core 1, priority 10.
 */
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

/*
 * TODO (DMA): set up the adc_continuous driver on ADC1_CH0 at SAMPLE_RATE_HZ
 * with a frame of SAMPLES_PER_BLOCK and register this as on_conv_done.
 * Interrupt context: notify the task and return, nothing else.
 *
 * static bool IRAM_ATTR on_conv_done(adc_continuous_handle_t h,
 *                                    const adc_continuous_evt_data_t *ev, void *arg)
 * {
 *     BaseType_t woken = pdFALSE;
 *     vTaskNotifyGiveFromISR(g_capture_task, &woken);
 *     return woken == pdTRUE;
 * }
 */

/* TODO: read the block from the ADC driver. Stub fills silence. */
static void read_block(int16_t *pcm)
{
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        pcm[i] = 0;
    }
}

/* TODO: port the DC-removal filter from stream.cpp. */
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

    /* TEMP: paced by vTaskDelayUntil until the DMA callback is in.
     * Replace with: ulTaskNotifyTake(pdTRUE, portMAX_DELAY); */
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(BLOCK_MS));
        timing_block_start(TIMING_CAPTURE);

        read_block(pcm);
        remove_dc(pcm);
        s_level = peak(pcm);

        if (s_tx_enabled) {
            pkt.seq       = seq++;
            pkt.predictor = enc.predictor;  /* state at packet start: each packet decodes alone */
            pkt.index     = enc.index;
            /* pkt.channel is filled in by the radio task */
            adpcm_encode(&enc, pcm, SAMPLES_PER_BLOCK, pkt.data);

            if (xQueueSend(g_tx_queue, &pkt, 0) != pdTRUE) {
                s_overruns++;  /* radio fell behind: drop, never wait */
            }
        }

        timing_block_end(TIMING_CAPTURE);
    }
}
