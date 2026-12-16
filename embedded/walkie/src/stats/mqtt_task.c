/**
 * mqtt_task.c - Host and evidence role. OPTIONAL: link stats to an MQTT broker.
 *
 * Every MQTT_PERIOD_MS it takes a copy of the latest status (the same one the
 * host gets) into a ring buffer, then sends the buffer, oldest first, while
 * the broker is reachable. It only peeks the status queue, so nothing else in
 * the firmware waits for it. Core 0, priority 1.
 *
 * Compiled out unless include/mqtt_secrets.h exists and this is board A
 * (see docs/mqtt.md). Wi-Fi shares the radio with Bluetooth, so a build
 * without it keeps the radio to BLE alone.
 */
#include "telemetry_enable.h"

#if MQTT_ENABLED
#include <time.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "common.h"
#include "config.h"
#include "telemetry_task.h"
#include "telemetry.h"

#define CLOCK_SET_AFTER 1700000000  /* any earlier time means SNTP has not answered */

static const char *TAG = "mqtt";
static volatile bool s_connected;
static volatile int  s_acked_id;  /* message id of the latest acknowledgement */

/* Runs in the event task. Reconnects forever; the MQTT client retries by itself. */
static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        esp_wifi_connect();
    }
}

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base;
    if (id == MQTT_EVENT_PUBLISHED)    s_acked_id = ((esp_mqtt_event_handle_t)data)->msg_id;
    if (id == MQTT_EVENT_CONNECTED)    s_connected = true;
    if (id == MQTT_EVENT_DISCONNECTED) s_connected = false;
}

/* NVS is already up: radio_init() does it for Bluetooth */
static void wifi_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));

    wifi_config_t cfg = { .sta = { .ssid = WIFI_SSID, .password = WIFI_PASSWORD } };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
    /* Modem sleep stays on (the default): it is required while Bluetooth runs */
    ESP_ERROR_CHECK(esp_wifi_start());
}

static esp_mqtt_client_handle_t mqtt_start(void)
{
    const esp_mqtt_client_config_t cfg = {
        .broker.address.uri = MQTT_BROKER_URI,
        .credentials.username = MQTT_USERNAME,
        .credentials.authentication.password = MQTT_PASSWORD,
    };
    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&cfg);
    if (!client) return NULL;
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, on_mqtt, NULL);
    ESP_ERROR_CHECK(esp_mqtt_client_start(client));
    return client;
}

/* QoS 1: true once the broker has acknowledged this message */
static bool publish_acked(esp_mqtt_client_handle_t client, const char *json, int len)
{
    s_acked_id = -1;
    int id = esp_mqtt_client_publish(client, MQTT_TOPIC, json, len, 1, 0);
    if (id < 0) return false;
    for (int waited = 0; waited < MQTT_ACK_TIMEOUT_MS && s_connected; waited += MQTT_ACK_POLL_MS) {
        if (s_acked_id == id) return true;
        vTaskDelay(pdMS_TO_TICKS(MQTT_ACK_POLL_MS));
    }
    return s_acked_id == id;
}

/* Send what is waiting, oldest first. A sample leaves the buffer only once the
 * broker has it, so a link that dies silently loses nothing. The price: a late
 * acknowledgement means the same sample can arrive twice. */
static void flush(esp_mqtt_client_handle_t client, telemetry_buf_t *buf)
{
    static char json[TELEMETRY_JSON_MAX];
    const telemetry_sample_t *s;

    while (s_connected && (s = telemetry_oldest(buf)) != NULL) {
        time_t now = time(NULL);
        uint32_t age = (uint32_t)(esp_timer_get_time() / 1000000) - s->taken_s;
        int64_t taken = now > CLOCK_SET_AFTER ? (int64_t)now - age : 0;
        int n = telemetry_json(s, taken, buf->dropped, json, sizeof(json));
        if (n > 0 && !publish_acked(client, json, n)) break;
        telemetry_pop(buf);
    }
}

void mqtt_task(void *arg)
{
    (void)arg;
    static telemetry_buf_t buf;

    wifi_start();
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));
    esp_mqtt_client_handle_t client = mqtt_start();
    if (!client) {
        ESP_LOGE(TAG, "client not created: telemetry off");
        vTaskDelete(NULL);
    }

    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(MQTT_PERIOD_MS));
        telemetry_sample_t s;
        if (xQueuePeek(g_status_queue, &s.st, 0) == pdTRUE) {
            s.taken_s = (uint32_t)(esp_timer_get_time() / 1000000);
            telemetry_push(&buf, &s);
        }
        flush(client, &buf);
    }
}
#endif /* MQTT_ENABLED */
