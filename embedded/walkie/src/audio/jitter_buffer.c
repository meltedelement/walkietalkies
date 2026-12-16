/** jitter_buffer.c - holds playback until a few packets are queued in the RX queue. */
#include "config.h"
#include "jitter_buffer.h"

static bool s_playing;

void jb_reset(void)
{
    s_playing = false;
}

bool jb_next(audio_packet_t *pkt, bool *underrun)
{
    *underrun = false;

    if (!s_playing) {
        if (uxQueueMessagesWaiting(g_rx_queue) < JB_START_PACKETS) {
            return false;  /* still filling */
        }
        s_playing = true;
    }

    if (xQueueReceive(g_rx_queue, pkt, 0) == pdTRUE) {
        return true;
    }

    /* Ran dry: refill before playing again. */
    s_playing = false;
    *underrun = true;
    return false;
}
