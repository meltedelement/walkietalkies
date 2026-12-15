/**
 * stats_task.c - Host and evidence role.
 * Every 5 s: CPU load per task, stack high-water marks, timing summary.
 * These numbers go on the resource slide. Core 0, priority 1.
 */
#include <stdio.h>
#include <string.h>
#include "common.h"            /* includes freertos/FreeRTOS.h, which must come first */
#include "freertos/semphr.h"
#include "config.h"
#include "stats.h"

static char s_report[1024];
static SemaphoreHandle_t s_lock;

static size_t build_report(char *buf, size_t len)
{
    size_t used = snprintf(buf, len, "task            abs_time  %%cpu\n");
    /* Needs CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS (sdkconfig.defaults) */
    vTaskGetRunTimeStats(buf + used);  /* TODO: size check; ~40 bytes per task */
    used = strlen(buf);

    /* TODO: stack high-water marks: uxTaskGetStackHighWaterMark(handle) for
     * each task. Needs the handles from main.c, or use uxTaskGetSystemState(). */

    used += timing_report(buf + used, len - used);
    return used;
}

size_t stats_report(char *buf, size_t len)
{
    if (!s_lock) return snprintf(buf, len, "stats not ready\n");
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strncpy(buf, s_report, len - 1);
    buf[len - 1] = '\0';
    xSemaphoreGive(s_lock);
    return strlen(buf);
}

void stats_task(void *arg)
{
    (void)arg;
    static char scratch[sizeof(s_report)];
    s_lock = xSemaphoreCreateMutex();

    for (;;) {
        build_report(scratch, sizeof(scratch));
        xSemaphoreTake(s_lock, portMAX_DELAY);
        memcpy(s_report, scratch, sizeof(s_report));
        xSemaphoreGive(s_lock);

        /* TODO (optional): hand a summary to mqtt_task via a queue */
        vTaskDelay(pdMS_TO_TICKS(STATS_PERIOD_MS));
    }
}
