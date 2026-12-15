/**
 * stress.c - Host and evidence role.
 * "stress on": a low-priority task burns CPU on the audio core. The timing
 * pins and under=0 over=0 must not change. That is the overload test.
 */
#include "esp_timer.h"
#include "common.h"
#include "config.h"
#include "stats.h"

static volatile bool s_on;

void stress_set(bool on) { s_on = on; }

void stress_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!s_on) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        /* Busy-wait, then rest briefly so the idle task (and its watchdog) still runs */
        int64_t until = esp_timer_get_time() + (int64_t)STRESS_BUSY_MS * 1000;
        while (esp_timer_get_time() < until) {
            /* spin */
        }
        vTaskDelay(pdMS_TO_TICKS(STRESS_REST_MS));
    }
}
