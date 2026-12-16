/**
 * timing.c - Host and evidence role.
 * Timing pins for the scope (high during each audio block) plus a software
 * log of the worst period and worst processing time per channel.
 */
#include <stdio.h>
#include "esp_timer.h"
#include "pins.h"
#include "stats.h"

typedef struct {
    gpio_num_t pin;
    int64_t last_start_us;
    int64_t max_period_us;
    int64_t min_period_us;
    int64_t max_work_us;
} timing_t;

static timing_t s_t[TIMING_COUNT] = {
    [TIMING_CAPTURE]  = { .pin = PIN_TIMING_CAPTURE,  .min_period_us = INT64_MAX },
    [TIMING_PLAYBACK] = { .pin = PIN_TIMING_PLAYBACK, .min_period_us = INT64_MAX },
};

void timing_init(void)
{
    for (int i = 0; i < TIMING_COUNT; i++) {
        gpio_reset_pin(s_t[i].pin);
        gpio_set_direction(s_t[i].pin, GPIO_MODE_OUTPUT);
        gpio_set_level(s_t[i].pin, 0);
    }
}

void timing_block_start(timing_ch_t ch)
{
    timing_t *t = &s_t[ch];
    gpio_set_level(t->pin, 1);
    int64_t now = esp_timer_get_time();
    if (t->last_start_us) {
        int64_t period = now - t->last_start_us;
        if (period > t->max_period_us) t->max_period_us = period;
        if (period < t->min_period_us) t->min_period_us = period;
    }
    t->last_start_us = now;
}

void timing_block_end(timing_ch_t ch)
{
    timing_t *t = &s_t[ch];
    int64_t work = esp_timer_get_time() - t->last_start_us;
    if (work > t->max_work_us) t->max_work_us = work;
    gpio_set_level(t->pin, 0);
}

size_t timing_report(char *buf, size_t len)
{
    static const char *NAMES[] = { "capture", "playback" };
    size_t used = 0;
    for (int i = 0; i < TIMING_COUNT && used + 1 < len; i++) {
        int r = snprintf(buf + used, len - used,
                         "timing %s period_min=%lldus period_max=%lldus work_max=%lldus\n",
                         NAMES[i], s_t[i].min_period_us, s_t[i].max_period_us, s_t[i].max_work_us);
        if (r < 0) break;
        /* snprintf returns the length it wanted; never count past the buffer */
        used += (size_t)r < len - used ? (size_t)r : len - used - 1;
    }
    return used;
}
