/**
 * loopback_test - mic straight to speaker on one board, with a report once a
 * second. Every few seconds it switches between plain sound and sound that has
 * been through ADPCM, to compare them by ear.
 */
#include <stdio.h>
#include <string.h>
#include "esp_timer.h"
#include "adpcm.h"
#include "common.h"
#include "config.h"
#include "dsp.h"
#include "mic.h"
#include "speaker.h"

#define BLOCKS_PER_REPORT (1000 / BLOCK_MS)  /* one second */
#define LOOPBACK_VOLUME   8                  /* of 10. Turn down if the speaker howls */

#define BLOCKS_PER_SWITCH (5 * BLOCKS_PER_REPORT)

typedef struct {
    bool     adpcm;    /* the speaker is playing the compressed version */
    uint16_t peak;     /* loudest sample after gain; 32767 or more means it clipped */
    uint32_t work_us;  /* longest time spent processing one block */
    uint32_t codec_us; /* the part of it spent in ADPCM */
    uint32_t late;
    uint32_t lost;
} report_t;

static QueueHandle_t s_reports;

/* Compress a block and rebuild it, as the two boards will. */
static void through_adpcm(adpcm_state_t *enc, const int16_t *in, int16_t *out)
{
    static uint8_t data[ADPCM_DATA_BYTES];
    adpcm_state_t dec = *enc;  /* what the packet header carries */
    adpcm_encode(enc, in, SAMPLES_PER_BLOCK, data);
    adpcm_decode(&dec, data, SAMPLES_PER_BLOCK, out);
}

static void loopback_task(void *arg)
{
    static int16_t pcm[SAMPLES_PER_BLOCK];
    static int16_t rebuilt[SAMPLES_PER_BLOCK];
    static uint8_t dac[SAMPLES_PER_BLOCK];
    dc_filter_t dc = {0};
    adpcm_state_t enc = {0};
    report_t r = {0};
    int blocks = 0, since_switch = 0;
    bool use_adpcm = false;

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

        /* Always runs, so switching makes no jump in the sound or the timing. */
        int64_t codec_start = esp_timer_get_time();
        through_adpcm(&enc, pcm, rebuilt);
        uint32_t codec_us = (uint32_t)(esp_timer_get_time() - codec_start);

        int16_t *play = use_adpcm ? rebuilt : pcm;
        dsp_volume(play, LOOPBACK_VOLUME);
        dsp_to_dac(play, dac);
        uint32_t work_us = (uint32_t)(esp_timer_get_time() - start);

        speaker_write_block(dac);

        if (peak > r.peak) r.peak = peak;
        if (work_us > r.work_us) r.work_us = work_us;
        if (codec_us > r.codec_us) r.codec_us = codec_us;
        if (++blocks == BLOCKS_PER_REPORT) {
            r.adpcm = use_adpcm;
            r.late = speaker_late_blocks();
            r.lost = mic_lost_blocks();
            xQueueOverwrite(s_reports, &r);
            r = (report_t){0};
            blocks = 0;
        }
        if (++since_switch == BLOCKS_PER_SWITCH) {
            since_switch = 0;
            use_adpcm = !use_adpcm;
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
        printf("%s peak=%u work=%luus codec=%luus late=%lu lost=%lu\n",
               r.adpcm ? "ADPCM" : "plain", r.peak, (unsigned long)r.work_us,
               (unsigned long)r.codec_us, (unsigned long)r.late, (unsigned long)r.lost);
    }
}
