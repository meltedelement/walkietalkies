#pragma once
typedef enum {
    GPIO_NUM_2 = 2, GPIO_NUM_16 = 16, GPIO_NUM_17 = 17,
    GPIO_NUM_25 = 25, GPIO_NUM_27 = 27, GPIO_NUM_36 = 36,
} gpio_num_t;
int gpio_get_level(gpio_num_t pin);
