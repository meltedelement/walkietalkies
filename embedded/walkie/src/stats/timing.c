/**
 * timing.c - Host and evidence role.
 * Timing pins for the scope (high during each audio block) plus a software
 * log of the shortest/longest period and longest processing time per channel.
 *
 * Kept twice: for the current stats period (reset by every timing_report(),
 * so one bad moment can't hide later results) and since boot (so nothing is
 * ever lost). The audio tasks on core 1 write, the stats task on core 0
 * reads, so both sides use a short critical section.
 */
#include <stdio.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "pins.h"
#include "stats.h"

typedef struct {
    uint32_t blocks;
    int64_t  min_period_us;
    int64_t  max_period_us;
    int64_t  max_work_us;
} worst_t;

typedef struct {
    gpio_num_t pin;
    int64_t last_start_us;
    worst_t period;  /* since the last report */
    worst_t boot;    /* since boot            */
} timing_t;

#define WORST_INIT { .min_period_us = INT64_MAX }

static timing_t s_t[TIMING_COUNT] = {
    [TIMING_CAPTURE]  = { .pin = PIN_TIMING_CAPTURE,  .period = WORST_INIT, .boot = WORST_INIT },
    [TIMING_PLAYBACK] = { .pin = PIN_TIMING_PLAYBACK, .period = WORST_INIT, .boot = WORST_INIT },
};
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_window_start_us;

void timing_init(void)
{
    for (int i = 0; i < TIMING_COUNT; i++) {
        gpio_reset_pin(s_t[i].pin);
        gpio_set_direction(s_t[i].pin, GPIO_MODE_OUTPUT);
        gpio_set_level(s_t[i].pin, 0);
    }
}

static void add_period(worst_t *w, int64_t period)
{
    w->blocks++;
    if (period > w->max_period_us) w->max_period_us = period;
    if (period < w->min_period_us) w->min_period_us = period;
}

void timing_block_start(timing_ch_t ch)
{
    timing_t *t = &s_t[ch];
    gpio_set_level(t->pin, 1);
    int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_mux);
    if (t->last_start_us) {
        int64_t period = now - t->last_start_us;
        add_period(&t->period, period);
        add_period(&t->boot, period);
    }
    t->last_start_us = now;
    taskEXIT_CRITICAL(&s_mux);
}

void timing_block_end(timing_ch_t ch)
{
    timing_t *t = &s_t[ch];
    taskENTER_CRITICAL(&s_mux);
    int64_t work = esp_timer_get_time() - t->last_start_us;
    if (work > t->period.max_work_us) t->period.max_work_us = work;
    if (work > t->boot.max_work_us)   t->boot.max_work_us = work;
    taskEXIT_CRITICAL(&s_mux);
    gpio_set_level(t->pin, 0);
}

static int format_worst(char *buf, size_t len, const worst_t *w)
{
    if (w->blocks == 0) return snprintf(buf, len, "no blocks yet");
    return snprintf(buf, len, "n=%lu period %lld-%lldus work_max=%lldus",
                    (unsigned long)w->blocks, w->min_period_us, w->max_period_us, w->max_work_us);
}

/*
 * One line per channel, e.g.
 *   timing capture last 5.0 s: n=250 period 19988-20002us work_max=79us | since boot: n=9000 period ...
 * Call once per stats period: it starts the next period.
 */
size_t timing_report(char *buf, size_t len)
{
    static const char *NAMES[] = { "capture", "playback" };
    worst_t period[TIMING_COUNT], boot[TIMING_COUNT];

    int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < TIMING_COUNT; i++) {
        period[i] = s_t[i].period;
        boot[i]   = s_t[i].boot;
        s_t[i].period = (worst_t)WORST_INIT;
    }
    taskEXIT_CRITICAL(&s_mux);
    int64_t window_ms = (now - s_window_start_us) / 1000;
    s_window_start_us = now;

    size_t used = 0;
    for (int i = 0; i < TIMING_COUNT && used + 1 < len; i++) {
        char p[64], b[64];
        format_worst(p, sizeof(p), &period[i]);
        format_worst(b, sizeof(b), &boot[i]);
        int r = snprintf(buf + used, len - used, "timing %s last %lld.%lld s: %s | since boot: %s\n",
                         NAMES[i], window_ms / 1000, window_ms / 100 % 10, p, b);
        if (r < 0) break;
        /* snprintf returns the length it wanted; never count past the buffer */
        used += (size_t)r < len - used ? (size_t)r : len - used - 1;
    }
    return used;
}
