/**
 * espnow_ping - build step 2. Flash on both boards. Each sends a 166-byte
 * audio_packet_t 50 times a second and counts lost packets from the other
 * board by sequence number. Done when the count is right after switching one
 * board off and on.
 */
#include "common.h"
#include "config.h"

void app_main(void)
{
    /* TODO:
     *  - Wi-Fi station mode, esp_now_init(), broadcast peer FF:FF:FF:FF:FF:FF
     *    (same as radio_init() in walkie/src/radio/radio_task.c)
     *  - receive callback: xQueueSend(..., 0) and return
     *  - task: send one packet every BLOCK_MS; print rx and lost once a second
     */
}
