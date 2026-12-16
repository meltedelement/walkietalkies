/* Copy to mqtt_secrets.h (git-ignored) and fill in, then rebuild board A. */
#pragma once

#define WIFI_SSID       "your-hotspot"         /* 2.4 GHz only: the ESP32 has no 5 GHz */
#define WIFI_PASSWORD   "your-password"
#define MQTT_BROKER_URI "mqtt://alderaan.software-engineering.ie"  /* course broker. Local stack: mqtt://<laptop IP> */
#define MQTT_USERNAME   ""
#define MQTT_PASSWORD   ""
#define MQTT_TOPIC      "cs4447/computahbroken/walkie/stats"
