/** radio.h - Radio role: ESP-NOW link. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

void radio_init(void);          /* Wi-Fi station + ESP-NOW + broadcast peer; call before tasks */
void radio_task(void *arg);
void radio_set_channel(uint8_t ch);
uint32_t radio_rx_count(void);
uint32_t radio_lost_count(void);
bool radio_rx_active(void);     /* a packet arrived in the last RX_ACTIVE_TIMEOUT_MS */
