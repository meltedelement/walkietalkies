/**
 * loopback_test - the whole audio path on one board: the real capture and
 * playback tasks, with a stand-in for the radio between their queues. The
 * stand-in changes how it delivers packets every few seconds, and "releases the
 * button" between each, so the jitter buffer is tested too.
 */
#include <stdio.h>
#include "common.h"
#include "config.h"
#include "audio.h"
#include "stats.h"

#define TALK_MS       8000
#define PAUSE_MS      2000
#define BUNCH_MS      30    /* a BLE connection interval */
#define LOSE_ONE_IN   20    /* 5% */
#define TEST_VOLUME   8     /* of 10. Turn down if the speaker howls */

typedef enum { SMOOTH, BUNCHED, LOSSY, MODE_COUNT } delivery_t;
static const char *const MODE_NAMES[] = { "smooth", "bunched", "lossy" };

QueueHandle_t g_tx_queue;
QueueHandle_t g_rx_queue;

static volatile delivery_t s_mode;

static void fake_radio_task(void *arg)
{
    audio_packet_t pkt;
    for (;;) {
        if (s_mode == BUNCHED) {
            vTaskDelay(pdMS_TO_TICKS(BUNCH_MS));
            while (xQueueReceive(g_tx_queue, &pkt, 0) == pdTRUE) {
                xQueueSend(g_rx_queue, &pkt, 0);
            }
        } else if (xQueueReceive(g_tx_queue, &pkt, pdMS_TO_TICKS(BUNCH_MS)) == pdTRUE) {
            if (s_mode == LOSSY && pkt.seq % LOSE_ONE_IN == 0) continue;
            xQueueSend(g_rx_queue, &pkt, 0);
        }
    }
}

void app_main(void)
{
    g_tx_queue = xQueueCreate(TX_QUEUE_LEN, sizeof(audio_packet_t));
    g_rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(audio_packet_t));
    configASSERT(g_tx_queue && g_rx_queue);

    timing_init();
    playback_set_volume(TEST_VOLUME);

    TaskHandle_t capture, playback;
    xTaskCreatePinnedToCore(capture_task, "capture", STACK_CAPTURE, NULL, PRIO_CAPTURE, &capture, CORE_AUDIO);
    xTaskCreatePinnedToCore(playback_task, "playback", STACK_PLAYBACK, NULL, PRIO_PLAYBACK, &playback, CORE_AUDIO);
    xTaskCreatePinnedToCore(fake_radio_task, "radio", STACK_RADIO, NULL, PRIO_RADIO, NULL, CORE_COMMS);

    static char timing[256];
    for (;;) {
        capture_set_tx(true);
        vTaskDelay(pdMS_TO_TICKS(TALK_MS));
        capture_set_tx(false);
        vTaskDelay(pdMS_TO_TICKS(PAUSE_MS));

        timing_report(timing, sizeof(timing));
        printf("%s: level=%u under=%lu over=%lu stack_free: capture=%u playback=%u\n%s",
               MODE_NAMES[s_mode], capture_level(), (unsigned long)playback_underruns(),
               (unsigned long)capture_overruns(), (unsigned)uxTaskGetStackHighWaterMark(capture),
               (unsigned)uxTaskGetStackHighWaterMark(playback), timing);
        s_mode = (s_mode + 1) % MODE_COUNT;
    }
}
