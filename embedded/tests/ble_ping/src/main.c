/**
 * ble_ping - build step 2. Flash env firebeetle32 on board A and firebeetle32_b
 * on board B. Each sends a 166-byte audio_packet_t every BLOCK_MS (50 per second)
 * and counts the other board's packets, using the real radio_task.c, ble_link.c
 * and loss counter. Both send at once, which is twice the load of a real talk.
 *
 * Output, once a second on the USB serial port (115200):
 *   link=<up|down> tx=<queued> rx=<received> lost=<lost> late=<late> resync=<restarts> sendfail=<n>
 *
 * `sendfail` grows while the link is down: those packets are dropped, not kept.
 *
 * Done (definition of done, Loss counting): after switching one board off and
 * on, `lost` on the other stays small and does NOT jump by tens of thousands.
 * `resync` is not incremented by a normal power cycle (the quiet gap is enough).
 *
 * Optional checks, set with -DNAME=value in build_flags:
 *   PING_DROP_EVERY=N   skip every Nth packet on purpose (seq still advances).
 *                       The other board's `lost` must then be about
 *                       tx / (N - 1) (N=10: one lost per nine sent), give or
 *                       take one. Proves the count against a known answer.
 *   PING_BURST_MS=T     send for T ms, stay quiet for T ms, repeat; seq carries
 *                       on across the gap, like push-to-talk. `lost` must not
 *                       grow during the quiet part.
 */
#include <stdio.h>
#include "common.h"
#include "config.h"
#include "radio.h"
#include "packet.h"

#ifndef PING_DROP_EVERY
#define PING_DROP_EVERY 0
#endif
#ifndef PING_BURST_MS
#define PING_BURST_MS 0
#endif

QueueHandle_t g_tx_queue;
QueueHandle_t g_rx_queue;
QueueHandle_t g_ctrl_tx_queue;   /* control messages: needed by the link code, unused here */
QueueHandle_t g_ctrl_rx_queue;

static volatile uint32_t s_sent;

/* Queues one tone packet per block, as the capture task will. */
static void sender_task(void *arg)
{
    (void)arg;
    adpcm_state_t enc = {0};
    audio_packet_t pkt;
    uint16_t seq = 0;
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t phase_ms = 0;

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(BLOCK_MS));
        phase_ms += BLOCK_MS;

        if (PING_BURST_MS && (phase_ms / PING_BURST_MS) % 2 == 1) continue;   /* quiet half */

        packet_make_tone(&pkt, &enc, seq);
#if PING_DROP_EVERY
        bool skip = (seq % PING_DROP_EVERY) == (PING_DROP_EVERY - 1);
#else
        bool skip = false;
#endif
        seq++;
        if (skip) continue;                          /* deliberate loss: seq advanced, packet not sent */

        if (xQueueSend(g_tx_queue, &pkt, 0) == pdTRUE) s_sent++;
    }
}

/* Drains the RX queue (nothing plays it) and prints the counters. */
static void report_task(void *arg)
{
    (void)arg;
    audio_packet_t pkt;
    TickType_t next = xTaskGetTickCount() + pdMS_TO_TICKS(1000);

    for (;;) {
        int32_t left;
        while ((left = (int32_t)(next - xTaskGetTickCount())) > 0) {
            xQueueReceive(g_rx_queue, &pkt, (TickType_t)left);
        }

        next += pdMS_TO_TICKS(1000);
        printf("link=%s tx=%u rx=%u lost=%u late=%u resync=%u sendfail=%u\n",
               radio_link_up() ? "up" : "down", (unsigned)s_sent, (unsigned)radio_rx_count(), (unsigned)radio_lost_count(),
               (unsigned)radio_late_count(), (unsigned)radio_resync_count(),
               (unsigned)radio_send_fail_count());
    }
}

void app_main(void)
{
    g_tx_queue = xQueueCreate(TX_QUEUE_LEN, sizeof(audio_packet_t));
    g_rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(audio_packet_t));
    g_ctrl_tx_queue = xQueueCreate(CTRL_QUEUE_LEN, sizeof(ctrl_frame_t));
    g_ctrl_rx_queue = xQueueCreate(CTRL_QUEUE_LEN, sizeof(ctrl_frame_t));
    configASSERT(g_tx_queue && g_rx_queue && g_ctrl_tx_queue && g_ctrl_rx_queue);

    radio_init();
    ble_link_init();

    xTaskCreatePinnedToCore(radio_task,  "radio",  STACK_RADIO, NULL, PRIO_RADIO, NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(sender_task, "sender", 4096,        NULL, 5,          NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(report_task, "report", 4096,        NULL, 3,          NULL, CORE_COMMS);
}
