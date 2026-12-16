/**
 * main.c - creates the queues and starts the tasks. Nothing else.
 * See config.h for the priority / core / stack table.
 */
#include "common.h"
#include "config.h"
#include "audio.h"
#include "radio.h"
#include "control.h"
#include "host.h"
#include "stats.h"
#include "telemetry_enable.h"
#if MQTT_ENABLED
#include "telemetry_task.h"
#endif

QueueHandle_t g_tx_queue;
QueueHandle_t g_rx_queue;
QueueHandle_t g_cmd_queue;
QueueHandle_t g_status_queue;
QueueHandle_t g_ctrl_tx_queue;
QueueHandle_t g_ctrl_rx_queue;

TaskHandle_t g_capture_task;
TaskHandle_t g_playback_task;
TaskHandle_t g_control_task;

void app_main(void)
{
    g_tx_queue     = xQueueCreate(TX_QUEUE_LEN, sizeof(audio_packet_t));
    g_rx_queue     = xQueueCreate(RX_QUEUE_LEN, sizeof(audio_packet_t));
    g_cmd_queue    = xQueueCreate(CMD_QUEUE_LEN, sizeof(command_t));
    g_status_queue = xQueueCreate(1, sizeof(status_t));
    g_ctrl_tx_queue = xQueueCreate(CTRL_QUEUE_LEN, sizeof(ctrl_frame_t));
    g_ctrl_rx_queue = xQueueCreate(CTRL_QUEUE_LEN, sizeof(ctrl_frame_t));
    configASSERT(g_tx_queue && g_rx_queue && g_cmd_queue && g_status_queue);
    configASSERT(g_ctrl_tx_queue && g_ctrl_rx_queue);

    timing_init();
    led_init();
    radio_init();
    ble_link_init();   /* after radio_init(): received audio goes into its queue */

    /* Core 1: hard 20 ms deadlines */
    xTaskCreatePinnedToCore(capture_task,  "capture",  STACK_CAPTURE,  NULL, PRIO_CAPTURE,  &g_capture_task,  CORE_AUDIO);
    xTaskCreatePinnedToCore(playback_task, "playback", STACK_PLAYBACK, NULL, PRIO_PLAYBACK, &g_playback_task, CORE_AUDIO);
    xTaskCreatePinnedToCore(control_task,  "control",  STACK_CONTROL,  NULL, PRIO_CONTROL,  &g_control_task,  CORE_AUDIO);

    /* Core 0: everything that can stall */
    xTaskCreatePinnedToCore(radio_task,    "radio",    STACK_RADIO,    NULL, PRIO_RADIO,    NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(ble_link_task, "blelink",  STACK_BLELINK,  NULL, PRIO_BLELINK,  NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(host_task,     "host",     STACK_HOST,     NULL, PRIO_HOST,     NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(stats_task,    "stats",    STACK_STATS,    NULL, PRIO_STATS,    NULL, CORE_COMMS);
    xTaskCreatePinnedToCore(stress_task,   "stress",   STACK_STRESS,   NULL, PRIO_STRESS,   NULL, STRESS_CORE);

#if MQTT_ENABLED
    xTaskCreatePinnedToCore(mqtt_task,     "mqtt",     STACK_MQTT,     NULL, PRIO_MQTT,     NULL, CORE_COMMS);
#endif

    ptt_isr_init();  /* after g_control_task exists, so the ISR has a task to notify */
}
