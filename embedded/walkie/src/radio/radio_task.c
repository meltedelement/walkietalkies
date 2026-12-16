/**
 * radio_task.c - Radio and control role.
 * TX queue -> esp_now_send (broadcast). ESP-NOW receive callback -> raw RX
 * queue -> this task filters by channel, counts loss, forwards to RX queue.
 * Core 0, priority 7.
 */
#include <string.h>
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "common.h"
#include "config.h"
#include "radio.h"
#include "seq_track.h"

static const uint8_t BROADCAST[ESP_NOW_ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static QueueHandle_t     s_raw_rx_queue;  /* callback -> radio task */
static volatile uint8_t  s_channel = DEFAULT_CHANNEL;
static volatile uint32_t s_rx_count;
static seq_tracker_t     s_seq;            /* written by the radio task only */
static volatile uint32_t s_send_fail;
static volatile int64_t  s_last_rx_us;

void     radio_set_channel(uint8_t ch) { s_channel = ch; }
uint32_t radio_rx_count(void)          { return s_rx_count; }
uint32_t radio_lost_count(void)        { return s_seq.lost; }
uint32_t radio_resync_count(void)      { return s_seq.resyncs; }
uint32_t radio_late_count(void)        { return s_seq.late; }
uint32_t radio_send_fail_count(void)   { return s_send_fail; }
bool     radio_rx_active(void)
{
    return s_last_rx_us != 0 &&
           (esp_timer_get_time() - s_last_rx_us) < (int64_t)RX_ACTIVE_TIMEOUT_MS * 1000;
}

/* Runs in the Wi-Fi task: copy into a queue and return. No other work. */
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    if (len != sizeof(audio_packet_t)) return;
    xQueueSend(s_raw_rx_queue, data, 0);  /* full -> dropped, shows up as loss */
}

void radio_init(void)
{
    s_raw_rx_queue = xQueueCreate(RAW_RX_QUEUE_LEN, sizeof(audio_packet_t));
    configASSERT(s_raw_rx_queue);

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_recv));

    esp_now_peer_info_t peer = {0};
    memcpy(peer.peer_addr, BROADCAST, ESP_NOW_ETH_ALEN);
    peer.channel = 0;  /* current Wi-Fi channel */
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));
}

static void handle_rx(const audio_packet_t *pkt)
{
    if (pkt->channel != s_channel) return;  /* other talk channel: ignore */

    int64_t now_us = esp_timer_get_time();
    seq_on_packet(&s_seq, pkt->seq, (uint32_t)(now_us / 1000));  /* loss rules: seq_track.h */
    s_rx_count++;
    s_last_rx_us = now_us;

    xQueueSend(g_rx_queue, pkt, 0);  /* full -> playback is behind; drop */
}

void radio_task(void *arg)
{
    (void)arg;
    audio_packet_t pkt;
    seq_init(&s_seq);

    /* Wait on both queues at once. Queues must be empty when added. */
    QueueSetHandle_t set = xQueueCreateSet(TX_QUEUE_LEN + RAW_RX_QUEUE_LEN);
    configASSERT(set);
    xQueueAddToSet(g_tx_queue, set);
    xQueueAddToSet(s_raw_rx_queue, set);

    for (;;) {
        QueueSetMemberHandle_t q = xQueueSelectFromSet(set, portMAX_DELAY);

        if (q == g_tx_queue && xQueueReceive(g_tx_queue, &pkt, 0) == pdTRUE) {
            pkt.channel = s_channel;
            if (esp_now_send(BROADCAST, (const uint8_t *)&pkt, sizeof(pkt)) != ESP_OK) {
                s_send_fail++;  /* not handed to the radio: Wi-Fi busy or queue full */
            }
        } else if (q == s_raw_rx_queue && xQueueReceive(s_raw_rx_queue, &pkt, 0) == pdTRUE) {
            handle_rx(&pkt);
        }
    }
}
