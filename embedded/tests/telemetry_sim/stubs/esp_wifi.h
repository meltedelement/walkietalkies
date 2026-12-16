#pragma once
#include "esp_event.h"
extern const char *const WIFI_EVENT;
enum { WIFI_EVENT_STA_START, WIFI_EVENT_STA_DISCONNECTED };
typedef struct { int unused; } wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() { 0 }
typedef union { struct { char ssid[32]; char password[64]; } sta; } wifi_config_t;
enum { WIFI_MODE_STA, WIFI_IF_STA };
esp_err_t esp_wifi_init(const wifi_init_config_t *c);
esp_err_t esp_wifi_set_mode(int mode);
esp_err_t esp_wifi_set_config(int iface, wifi_config_t *c);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_connect(void);
