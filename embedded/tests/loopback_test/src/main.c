/**
 * loopback_test - mic straight to speaker on one board.
 * So far: reads the mic and reports on it once a second.
 */
#include <stdio.h>
#include "esp_timer.h"
#include "common.h"
#include "config.h"
#include "mic.h"

#define BLOCKS_PER_REPORT (1000 / BLOCK_MS)  /* one second */

typedef struct {
    float    blocks_per_s;
    int      mean, min, max;
    uint32_t lost;
} mic_report_t;

static QueueHandle_t s_reports;

static void mic_task(void *arg)
{
    static int16_t pcm[SAMPLES_PER_BLOCK];

    mic_init();
    mic_read_block(pcm);  /* start timing from a block boundary */
    int64_t start = esp_timer_get_time();

    for (;;) {
        int32_t sum = 0;
        int min = INT16_MAX, max = INT16_MIN;

        for (int b = 0; b < BLOCKS_PER_REPORT; b++) {
            mic_read_block(pcm);
            for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
                sum += pcm[i];
                if (pcm[i] < min) min = pcm[i];
                if (pcm[i] > max) max = pcm[i];
            }
        }

        int64_t now = esp_timer_get_time();
        mic_report_t r = {
            .blocks_per_s = BLOCKS_PER_REPORT * 1e6f / (now - start),
            .mean = sum / (BLOCKS_PER_REPORT * SAMPLES_PER_BLOCK),
            .min  = min,
            .max  = max,
            .lost = mic_lost_blocks(),
        };
        start = now;
        xQueueOverwrite(s_reports, &r);
    }
}

void app_main(void)
{
    s_reports = xQueueCreate(1, sizeof(mic_report_t));
    configASSERT(s_reports);
    xTaskCreatePinnedToCore(mic_task, "mic", STACK_CAPTURE, NULL, PRIO_CAPTURE, NULL, CORE_AUDIO);

    /* Printing is slow, so it happens here and not in the mic task. */
    mic_report_t r;
    for (;;) {
        xQueueReceive(s_reports, &r, portMAX_DELAY);
        printf("blocks/s=%.2f mean=%d min=%d max=%d swing=%d lost=%lu\n",
               r.blocks_per_s, r.mean, r.min, r.max, r.max - r.min, (unsigned long)r.lost);
    }
}
