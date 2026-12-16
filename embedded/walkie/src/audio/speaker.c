/**
 * speaker.c - a timer interrupt writes one sample at a time to the DAC, using
 * two buffers: one plays while the other is filled.
 */
#include <stdatomic.h>
#include <string.h>
#include "driver/dac_oneshot.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "common.h"
#include "config.h"
#include "pins.h"
#include "speaker.h"

#define DAC_CHANNEL      DAC_CHAN_0  /* GPIO25 */
#define TICKS_PER_SAMPLE (SPEAKER_TIMER_HZ / SAMPLE_RATE_HZ)

_Static_assert(PIN_DAC == GPIO_NUM_25, "DAC_CHAN_0 is GPIO25");
_Static_assert(SPEAKER_TIMER_HZ % SAMPLE_RATE_HZ == 0, "sample period must be a whole number of ticks");

static dac_oneshot_handle_t s_dac;
static gptimer_handle_t     s_timer;
static TaskHandle_t         s_task;   /* the task that fills the buffers */

static uint8_t     s_buf[2][SAMPLES_PER_BLOCK];
static atomic_bool s_full[2];         /* set by the task, cleared by the ISR */
static atomic_uint s_late;

/* Used only by the ISR */
static int  s_play;                   /* which buffer is playing, 0 or 1       */
static int  s_pos;                    /* next sample in it                     */
static bool s_silent;                 /* playing silence: no buffer was ready  */

/* Used only by the task */
static int  s_fill;                   /* which buffer to fill next             */
static bool s_started;

/* Runs once per sample. */
static bool IRAM_ATTR on_sample(gptimer_handle_t timer, const gptimer_alarm_event_data_t *ev, void *arg)
{
    dac_oneshot_output_voltage(s_dac, s_silent ? DAC_SILENCE : s_buf[s_play][s_pos]);
    if (++s_pos < SAMPLES_PER_BLOCK) return false;

    /* End of a block: free the buffer, move to the other one, wake the task. */
    s_pos = 0;
    if (!s_silent) {
        s_full[s_play] = false;
        s_play ^= 1;
    }
    s_silent = !s_full[s_play];
    if (s_silent) s_late++;

    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(s_task, &woken);
    return woken == pdTRUE;
}

void speaker_init(void)
{
    s_task = xTaskGetCurrentTaskHandle();

    dac_oneshot_config_t dac_cfg = { .chan_id = DAC_CHANNEL };
    ESP_ERROR_CHECK(dac_oneshot_new_channel(&dac_cfg, &s_dac));
    ESP_ERROR_CHECK(dac_oneshot_output_voltage(s_dac, DAC_SILENCE));

    gptimer_config_t timer_cfg = {
        .clk_src       = GPTIMER_CLK_SRC_DEFAULT,
        .direction     = GPTIMER_COUNT_UP,
        .resolution_hz = SPEAKER_TIMER_HZ,
    };
    ESP_ERROR_CHECK(gptimer_new_timer(&timer_cfg, &s_timer));

    gptimer_event_callbacks_t callbacks = { .on_alarm = on_sample };
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(s_timer, &callbacks, NULL));

    gptimer_alarm_config_t alarm = {
        .alarm_count  = TICKS_PER_SAMPLE,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = true,  /* no drift */
    };
    ESP_ERROR_CHECK(gptimer_set_alarm_action(s_timer, &alarm));
    ESP_ERROR_CHECK(gptimer_enable(s_timer));
}

void speaker_write_block(const uint8_t *samples)
{
    /* The ISR also notifies after silent blocks, so re-check. */
    while (s_full[s_fill]) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }

    memcpy(s_buf[s_fill], samples, SAMPLES_PER_BLOCK);
    s_full[s_fill] = true;  /* hand over to the ISR */
    s_fill ^= 1;

    if (!s_started) {       /* start only once there is something to play */
        s_started = true;
        ESP_ERROR_CHECK(gptimer_start(s_timer));
    }
}

uint32_t speaker_late_blocks(void) { return s_late; }
