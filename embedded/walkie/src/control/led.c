/** led.c - status LED, on while transmitting. */
#include "pins.h"
#include "control.h"

void led_init(void)
{
    gpio_reset_pin(PIN_LED);
    gpio_set_direction(PIN_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LED, 0);
}

void led_set(bool on)
{
    gpio_set_level(PIN_LED, on ? 1 : 0);
}
