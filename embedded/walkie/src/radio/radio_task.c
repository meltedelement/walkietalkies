/**
 * radio_task.c - Radio and control role. Audio to and from the other board.
 * TX queue -> BLE link (ble_link.c). BLE receive callback -> raw RX queue ->
 * this task counts loss and forwards to the RX queue.
 * Core 0, priority 7.
 */
#include "esp_timer.h"
#include "nvs_flash.h"
#include "common.h"
#include "config.h"
#include "radio.h"
#include "seq_track.h"

static QueueHandle_t     s_raw_rx_queue;  /* callback -> radio task */
static volatile uint32_t s_rx_count;
static seq_tracker_t     s_seq;            /* written by the radio task only */
static volatile uint32_t s_send_fail;
static volatile int64_t  s_last_rx_us;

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

/* Runs in the NimBLE host task: copy into a queue and return. No other work. */
void radio_on_audio(const audio_packet_t *pkt)
{
    xQueueSend(s_raw_rx_queue, pkt, 0);  /* full -> dropped, shows up as loss */
}

void radio_init(void)
{
    s_raw_rx_queue = xQueueCreate(RAW_RX_QUEUE_LEN, sizeof(audio_packet_t));
    configASSERT(s_raw_rx_queue);

    /* The Bluetooth controller keeps its radio calibration in NVS */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

static void handle_rx(const audio_packet_t *pkt)
{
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
            if (!ble_link_send_audio(&pkt)) {
                s_send_fail++;  /* link down, or too much audio already waiting */
            }
        } else if (q == s_raw_rx_queue && xQueueReceive(s_raw_rx_queue, &pkt, 0) == pdTRUE) {
            handle_rx(&pkt);
        }
    }
}
