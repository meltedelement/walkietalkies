/** telemetry_enable.h - is MQTT in this build? Only with mqtt_secrets.h, and only on board A. */
#pragma once

#if !defined(BOARD_IS_B) && __has_include("mqtt_secrets.h")
#include "mqtt_secrets.h"
#define MQTT_ENABLED 1
#else
#define MQTT_ENABLED 0
#endif
