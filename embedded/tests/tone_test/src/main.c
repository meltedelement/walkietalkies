/** tone_test - plays a 1 kHz tone and reports late blocks and CPU use. */
#include <math.h>
#include <stdio.h>
#include "esp_timer.h"
#include "common.h"
#include "config.h"
#include "speaker.h"

#define TONE_HZ        1000
#define TONE_AMPLITUDE 40      /* out of 127 */
#define MEASURE_US     500000
#define REST_MS        500     /* lets the idle task feed its watchdog */
#define PRIO_MONITOR   1

/* A block must hold whole cycles, so it can repeat with no jump at the join. */
_Static_assert(SAMPLES_PER_BLOCK * TONE_HZ % SAMPLE_RATE_HZ == 0, "tone must fit the block");

static void tone_task(void *arg)
{
    static uint8_t block[SAMPLES_PER_BLOCK];
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        float angle = 2.0f * (float)M_PI * TONE_HZ * i / SAMPLE_RATE_HZ;
        block[i] = (uint8_t)lroundf(DAC_SILENCE + TONE_AMPLITUDE * sinf(angle));
    }

    speaker_init();
    for (;;) {
        speaker_write_block(block);
    }
}

/* Loop count over MEASURE_US: the busier the core, the lower it is. */
static uint32_t count_loops(void)
{
    uint32_t loops = 0;
    int64_t end = esp_timer_get_time() + MEASURE_US;
    while (esp_timer_get_time() < end) loops++;
    return loops;
}

static void monitor_task(void *arg)
{
    uint32_t quiet = count_loops();  /* before the speaker starts */
    xTaskCreatePinnedToCore(tone_task, "tone", STACK_PLAYBACK, NULL, PRIO_PLAYBACK, NULL, CORE_AUDIO);

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(REST_MS));
        uint32_t busy = count_loops();
        printf("late=%lu speaker_cpu=%.1f%%\n", (unsigned long)speaker_late_blocks(),
               100.0 * (1.0 - (double)busy / quiet));
    }
}

void app_main(void)
{
    xTaskCreatePinnedToCore(monitor_task, "monitor", STACK_STATS, NULL, PRIO_MONITOR, NULL, CORE_AUDIO);
}
