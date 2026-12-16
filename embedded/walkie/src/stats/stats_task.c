/**
 * stats_task.c - Host and evidence role.
 * Every STATS_PERIOD_MS (5 s) builds a report for the host "stats" command:
 * per task its core, priority, CPU use over the last period and its stack
 * headroom, then the timing summary. These numbers go on the resource slide.
 * Core 0, priority 1.
 *
 * CPU % is the share of one core over the last period (not since boot), so
 * the stress test shows up at full size as soon as one period has passed.
 * Stack numbers are in bytes (on ESP-IDF a stack word is one byte).
 */
#include <stdio.h>
#include <string.h>
#include "common.h"            /* includes freertos/FreeRTOS.h, which must come first */
#include "freertos/semphr.h"
#include "config.h"
#include "stats.h"

#define MAX_TASKS 32  /* ~16 today; the BLE stack adds a few */

static char s_report[STATS_REPORT_MAX];
static SemaphoreHandle_t s_lock;

/* Task snapshots: this period's and the previous one's, to diff run time */
static TaskStatus_t s_tasks[MAX_TASKS];
static struct {
    TaskHandle_t handle;
    configRUN_TIME_COUNTER_TYPE run_time;
} s_prev[MAX_TASKS];
static UBaseType_t s_prev_n;
static configRUN_TIME_COUNTER_TYPE s_prev_total;

/* Stack sizes of our own tasks, from config.h. System tasks show free only. */
static const struct { const char *name; uint32_t size; } STACK_SIZES[] = {
    { "capture",  STACK_CAPTURE  }, { "playback", STACK_PLAYBACK },
    { "control",  STACK_CONTROL  }, { "radio",    STACK_RADIO    },
    { "host",     STACK_HOST     }, { "stats",    STACK_STATS    },
    { "stress",   STACK_STRESS   },
};

static uint32_t stack_size(const char *name)
{
    for (size_t i = 0; i < sizeof(STACK_SIZES) / sizeof(STACK_SIZES[0]); i++) {
        if (strcmp(name, STACK_SIZES[i].name) == 0) return STACK_SIZES[i].size;
    }
    return 0;
}

static configRUN_TIME_COUNTER_TYPE prev_run_time(TaskHandle_t h)
{
    for (UBaseType_t i = 0; i < s_prev_n; i++) {
        if (s_prev[i].handle == h) return s_prev[i].run_time;
    }
    return 0;  /* new task: count all of its run time so far */
}

/* snprintf that never moves `used` past the end of the buffer */
#define APPEND(...) do { \
        if (used < len) { \
            int r_ = snprintf(buf + used, len - used, __VA_ARGS__); \
            if (r_ > 0) used += (size_t)r_ < len - used ? (size_t)r_ : len - used - 1; \
        } \
    } while (0)

/* Sort for the slide: core 0 first, then 1, then unpinned; high priority first */
static int task_order(const TaskStatus_t *a, const TaskStatus_t *b)
{
    BaseType_t ca = xTaskGetCoreID(a->xHandle), cb = xTaskGetCoreID(b->xHandle);
    if (ca != cb) return ca < cb ? -1 : 1;  /* tskNO_AFFINITY is the largest value */
    if (a->uxBasePriority != b->uxBasePriority) return a->uxBasePriority > b->uxBasePriority ? -1 : 1;
    return strcmp(a->pcTaskName, b->pcTaskName);
}

static size_t build_report(char *buf, size_t len)
{
    size_t used = 0;
    configRUN_TIME_COUNTER_TYPE total;
    UBaseType_t n_all = uxTaskGetNumberOfTasks();
    UBaseType_t n = uxTaskGetSystemState(s_tasks, MAX_TASKS, &total);
    if (n == 0 && n_all > 0) {
        /* Array too small: uxTaskGetSystemState fills nothing at all then */
        APPEND("stats: more than %d tasks, raise MAX_TASKS\n", MAX_TASKS);
        return used;
    }

    /* Unsigned subtraction is right across a counter wrap */
    configRUN_TIME_COUNTER_TYPE window = total - s_prev_total;
    if (window == 0) window = 1;

    /* Insertion sort, n is small */
    for (UBaseType_t i = 1; i < n; i++) {
        TaskStatus_t t = s_tasks[i];
        UBaseType_t j = i;
        while (j > 0 && task_order(&t, &s_tasks[j - 1]) < 0) { s_tasks[j] = s_tasks[j - 1]; j--; }
        s_tasks[j] = t;
    }

    APPEND("tasks: cpu %% of one core over the last %lu.%lu s, stack in bytes\n",
           (unsigned long)(window / 1000000), (unsigned long)(window / 100000 % 10));
    APPEND("task          core prio   cpu%%  stack free/size\n");
    for (UBaseType_t i = 0; i < n; i++) {
        const TaskStatus_t *t = &s_tasks[i];
        configRUN_TIME_COUNTER_TYPE ran = t->ulRunTimeCounter - prev_run_time(t->xHandle);
        uint32_t tenths = (uint32_t)((uint64_t)ran * 1000 / window);  /* 0.1 % units */
        BaseType_t core = xTaskGetCoreID(t->xHandle);
        char core_txt[12];
        if (core == tskNO_AFFINITY) snprintf(core_txt, sizeof(core_txt), "-");
        else                        snprintf(core_txt, sizeof(core_txt), "%d", (int)core);
        uint32_t size = stack_size(t->pcTaskName);

        APPEND("%-14.14s %3s %4u %4lu.%lu  %5u", t->pcTaskName, core_txt,
               (unsigned)t->uxBasePriority, (unsigned long)(tenths / 10),
               (unsigned long)(tenths % 10), (unsigned)t->usStackHighWaterMark);
        if (size) APPEND("/%lu", (unsigned long)size);
        APPEND("\n");
    }

    /* Remember this period for the next diff */
    for (UBaseType_t i = 0; i < n; i++) {
        s_prev[i].handle   = s_tasks[i].xHandle;
        s_prev[i].run_time = s_tasks[i].ulRunTimeCounter;
    }
    s_prev_n = n;
    s_prev_total = total;

    if (used < len) used += timing_report(buf + used, len - used);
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
