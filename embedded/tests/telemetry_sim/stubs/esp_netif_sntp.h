#pragma once
#include "esp_event.h"
typedef struct { const char *server; } esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(s) { s }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *c);
