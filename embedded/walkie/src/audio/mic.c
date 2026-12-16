/**
 * mic.c - the ADC samples on its own clock and DMA stores the readings. The
 * CPU is interrupted once per 20 ms frame, not once per sample.
 */
#include <stdatomic.h>
#include "esp_adc/adc_continuous.h"
#include "esp_attr.h"
#include "common.h"
#include "config.h"
#include "pins.h"
#include "mic.h"

#define READINGS_PER_FRAME (SAMPLES_PER_BLOCK * MIC_OVERSAMPLE)
#define FRAME_BYTES        (READINGS_PER_FRAME * sizeof(adc_digi_output_data_t))

_Static_assert(PIN_MIC == GPIO_NUM_36, "ADC1 channel 0 is GPIO36");

static adc_continuous_handle_t s_adc;
static TaskHandle_t            s_task;  /* the task that reads the blocks */
static atomic_uint             s_lost;

/* ISR: a frame is in the pool. */
static bool IRAM_ATTR on_frame(adc_continuous_handle_t adc, const adc_continuous_evt_data_t *ev, void *arg)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(s_task, &woken);
    return woken == pdTRUE;
}

/* ISR: the pool was full, so a frame was dropped. */
static bool IRAM_ATTR on_pool_full(adc_continuous_handle_t adc, const adc_continuous_evt_data_t *ev, void *arg)
{
    s_lost++;
    return false;
}

void mic_init(void)
{
    s_task = xTaskGetCurrentTaskHandle();

    adc_continuous_handle_cfg_t pool_cfg = {
        .max_store_buf_size = FRAME_BYTES * MIC_POOL_FRAMES,
        .conv_frame_size    = FRAME_BYTES,
    };
    ESP_ERROR_CHECK(adc_continuous_new_handle(&pool_cfg, &s_adc));

    adc_digi_pattern_config_t channel = {
        .atten     = ADC_ATTEN_DB_12,  /* widest input range, up to about 3.1 V */
        .channel   = ADC_CHANNEL_0,
        .unit      = ADC_UNIT_1,
        .bit_width = ADC_BITWIDTH_12,
    };
    adc_continuous_config_t adc_cfg = {
        .pattern_num    = 1,
        .adc_pattern    = &channel,
        .sample_freq_hz = SAMPLE_RATE_HZ * MIC_OVERSAMPLE,
        .conv_mode      = ADC_CONV_SINGLE_UNIT_1,
    };
    ESP_ERROR_CHECK(adc_continuous_config(s_adc, &adc_cfg));

    adc_continuous_evt_cbs_t callbacks = {
        .on_conv_done = on_frame,
        .on_pool_ovf  = on_pool_full,
    };
    ESP_ERROR_CHECK(adc_continuous_register_event_callbacks(s_adc, &callbacks, NULL));
    ESP_ERROR_CHECK(adc_continuous_start(s_adc));
}

void mic_read_block(int16_t *pcm)
{
    static adc_digi_output_data_t frame[READINGS_PER_FRAME];
    uint32_t got = 0;

    /* Try first, then sleep: a late task takes waiting frames straight away. */
    while (adc_continuous_read(s_adc, (uint8_t *)frame, FRAME_BYTES, &got, 0) != ESP_OK) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }

    /* Average each group of readings into one sample. */
    for (int i = 0; i < SAMPLES_PER_BLOCK; i++) {
        int sum = 0;
        for (int j = 0; j < MIC_OVERSAMPLE; j++) {
            sum += frame[i * MIC_OVERSAMPLE + j].type1.data;
        }
        pcm[i] = (int16_t)(sum / MIC_OVERSAMPLE);
    }
}

uint32_t mic_lost_blocks(void) { return s_lost; }
