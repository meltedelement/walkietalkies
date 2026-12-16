/**
 * mqtt_task.c - OPTIONAL, only after everything else works.
 * Lowest priority, core 0. Publishes link stats to the course broker and
 * buffers them in a ring buffer while offline. Not started from main.c yet.
 *
 * TODO once broker address, credentials and topic names are released:
 *   - connect to Wi-Fi AP (note: Wi-Fi then shares the radio with the BLE audio: measure loss again)
 *   - esp_mqtt_client_init / start
 *   - publish a JSON summary every STATS_PERIOD_MS
 *   - subscribe to a command topic and push command_t into g_cmd_queue
 */
#include "common.h"
