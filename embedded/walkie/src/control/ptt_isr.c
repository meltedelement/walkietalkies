/**
 * ptt_isr.c - Radio and control role.
 * Push-to-talk button, any-edge interrupt. The ISR only notifies the control
 * task; debouncing and the state change happen there.
 */
#include "common.h"
#include "pins.h"
#include "control.h"

static void IRAM_ATTR ptt_isr(void *arg)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(g_control_task, 0, eIncrement, &woken);
    portYIELD_FROM_ISR(woken);
}

void ptt_isr_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_PTT,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_PTT, ptt_isr, NULL));
}
