/** loopback_test - mic straight to speaker on one board, with a report once a second. */
#include <stdio.h>
#include <string.h>
#include "esp_timer.h"
#include "common.h"
#include "config.h"
#include "dsp.h"
#include "mic.h"
#include "speaker.h"

#define BLOCKS_PER_REPORT (1000 / BLOCK_MS)  /* one second */
#define LOOPBACK_VOLUME   8                  /* of 10. Turn down if the speaker howls */

typedef struct {
    uint16_t peak;     /* loudest sample after gain; 32767 or more means it clipped */
    uint32_t work_us;  /* longest time spent processing one block */
    uint32_t late;
    uint32_t lost;
} report_t;

static QueueHandle_t s_reports;

static void loopback_task(void *arg)
{
    static int16_t pcm[SAMPLES_PER_BLOCK];
    static uint8_t dac[SAMPLES_PER_BLOCK];
    dc_filter_t dc = {0};
    report_t r = {0};
    int blocks = 0;

    mic_init();
    speaker_init();

    /* One block of silence goes first, so each mic block is ready 20 ms early. */
    mic_read_block(pcm);
    memset(dac, DAC_SILENCE, sizeof(dac));
    speaker_write_block(dac);

    for (;;) {
        int64_t start = esp_timer_get_time();
        dsp_remove_dc(&dc, pcm);
        dsp_gain(pcm, MIC_GAIN);
        uint16_t peak = dsp_peak(pcm);
        dsp_volume(pcm, LOOPBACK_VOLUME);
        dsp_to_dac(pcm, dac);
        uint32_t work_us = (uint32_t)(esp_timer_get_time() - start);

        speaker_write_block(dac);

        if (peak > r.peak) r.peak = peak;
        if (work_us > r.work_us) r.work_us = work_us;
        if (++blocks == BLOCKS_PER_REPORT) {
            r.late = speaker_late_blocks();
            r.lost = mic_lost_blocks();
            xQueueOverwrite(s_reports, &r);
            r = (report_t){0};
            blocks = 0;
        }

        mic_read_block(pcm);
    }
}

void app_main(void)
{
    s_reports = xQueueCreate(1, sizeof(report_t));
    configASSERT(s_reports);
    xTaskCreatePinnedToCore(loopback_task, "loopback", STACK_CAPTURE, NULL, PRIO_CAPTURE, NULL, CORE_AUDIO);

    /* Printing is slow, so it happens here and not in the audio task. */
    report_t r;
    for (;;) {
        xQueueReceive(s_reports, &r, portMAX_DELAY);
        printf("peak=%u work=%luus late=%lu lost=%lu\n", r.peak, (unsigned long)r.work_us,
               (unsigned long)r.late, (unsigned long)r.lost);
    }
}
