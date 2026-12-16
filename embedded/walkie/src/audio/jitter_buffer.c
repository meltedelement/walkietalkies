/**
 * jitter_buffer.c - holds playback until a few packets are queued in the RX
 * queue. Time is counted in blocks, because jb_next() runs once per block.
 *
 * A stall in the BLE link makes packets late, then delivers them all together.
 * Playing every one of them would keep the rest of the talk that much behind, so
 * extra packets are skipped slowly until the delay is back to normal.
 */
#include "config.h"
#include "jitter_buffer.h"

#define TALK_END_BLOCKS (RX_ACTIVE_TIMEOUT_MS / BLOCK_MS)

static bool        s_playing;
static int         s_dry;      /* blocks since the queue ran dry, 0 = it has not      */
static int         s_waited;   /* blocks since the number of waiting packets changed  */
static UBaseType_t s_waiting;  /* packets waiting last time                           */
static int         s_behind;   /* blocks in a row with more queued than needed        */
static bool        s_have_seq;
static uint16_t    s_next_seq; /* the packet that should play next                    */

void jb_reset(void)
{
    s_playing  = false;
    s_dry      = 0;
    s_waited   = 0;
    s_waiting  = 0;
    s_behind   = 0;
    s_have_seq = false;
}

/* Not playing yet: is it time to start? */
static bool ready_to_play(bool *underrun)
{
    UBaseType_t waiting = uxQueueMessagesWaiting(g_rx_queue);

    /* Running dry looks the same for a late packet and the end of a talk. Only
     * packets that carry on soon afterwards prove it was a gap. */
    if (s_dry > 0) {
        if (waiting > 0) {
            *underrun = true;
            s_dry = 0;
        } else if (++s_dry > TALK_END_BLOCKS) {
            s_dry = 0;
        }
    }

    s_waited  = (waiting > 0 && waiting == s_waiting) ? s_waited + 1 : 0;
    s_waiting = waiting;

    /* A very short talk never fills the buffer: play it once no more is coming. */
    return waiting >= JB_START_PACKETS || s_waited >= JB_START_PACKETS;
}

bool jb_next(audio_packet_t *pkt, bool *underrun)
{
    *underrun = false;

    if (!s_playing) {
        if (!ready_to_play(underrun)) return false;
        s_playing  = true;
        s_waited   = 0;
        s_waiting  = 0;
        s_behind   = 0;
        s_have_seq = false;
    }

    /* Skip one packet at a time: a 20 ms skip is hard to hear, 100 ms is not. */
    bool behind = uxQueueMessagesWaiting(g_rx_queue) > JB_START_PACKETS;
    s_behind = behind ? s_behind + 1 : 0;
    if (s_behind >= JB_CATCH_UP_BLOCKS) {
        xQueueReceive(g_rx_queue, pkt, 0);
        s_next_seq = pkt->seq + 1;
        s_behind = 0;
    }

    if (xQueuePeek(g_rx_queue, pkt, 0) != pdTRUE) {
        s_playing = false;  /* ran dry: fill up again before playing */
        s_dry = 1;
        return false;
    }

    /* A lost packet becomes one block of silence, so the rest stay on time. Not
     * when behind: going straight on to the next packet helps to catch up. */
    uint16_t missing = (uint16_t)(pkt->seq - s_next_seq);
    if (s_have_seq && !behind && missing > 0 && missing <= JB_MAX_FILL) {
        s_next_seq++;
        return false;
    }

    xQueueReceive(g_rx_queue, pkt, 0);
    s_have_seq = true;
    s_next_seq = pkt->seq + 1;
    return true;
}
