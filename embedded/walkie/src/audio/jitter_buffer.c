/**
 * jitter_buffer.c - Audio role.
 * The RX queue is the buffer. Wait until JB_START_PACKETS are queued (60 ms),
 * then play one per block. If it runs dry, count an underrun and re-prime.
 */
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
            return false;  /* still priming: silence, not an underrun */
        }
        s_playing = true;
    }

    if (xQueueReceive(g_rx_queue, pkt, 0) == pdTRUE) {
        return true;
    }

    /* Ran dry mid-stream. TODO: tell apart "talker released PTT" from a real
     * underrun, e.g. by a gap of more than RX_ACTIVE_TIMEOUT_MS. */
    s_playing = false;
    *underrun = true;
    return false;
}
