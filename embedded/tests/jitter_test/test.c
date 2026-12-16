/**
 * test.c - checks the jitter buffer on a laptop. Each test is a string with one
 * character per 20 ms block: how many packets arrive just before it ('.' = none,
 * 'x' = one packet was lost on the way).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "jitter_buffer.h"

#define MAX_BLOCKS 100

/* ---------- Stand-in RX queue ---------- */

QueueHandle_t g_rx_queue;
static audio_packet_t s_queue[RX_QUEUE_LEN];
static unsigned       s_count;

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q) { (void)q; return s_count; }

BaseType_t xQueuePeek(QueueHandle_t q, void *item, TickType_t ticks)
{
    (void)q; (void)ticks;
    if (s_count == 0) return pdFALSE;
    memcpy(item, &s_queue[0], sizeof(audio_packet_t));
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks)
{
    if (xQueuePeek(q, item, ticks) != pdTRUE) return pdFALSE;
    s_count--;
    memmove(&s_queue[0], &s_queue[1], s_count * sizeof(audio_packet_t));
    return pdTRUE;
}

/* ---------- Tests ---------- */

static int s_failed;

/* played: one character per block, the last digit of the packet number or '-'
 * for silence. */
static void test(const char *name, const char *arrivals, const char *want, int want_under)
{
    char played[MAX_BLOCKS + 1] = {0};
    int under = 0;
    uint16_t seq = 1;

    s_count = 0;
    jb_reset();
    for (size_t i = 0; i < strlen(arrivals); i++) {
        if (arrivals[i] == 'x') seq++;
        else if (arrivals[i] != '.') {
            for (int n = arrivals[i] - '0'; n > 0 && s_count < RX_QUEUE_LEN; n--) {
                s_queue[s_count++] = (audio_packet_t){ .seq = seq++ };
            }
        }
        audio_packet_t pkt;
        bool underrun;
        played[i] = jb_next(&pkt, &underrun) ? (char)('0' + pkt.seq % 10) : '-';
        under += underrun;
    }

    int ok = strcmp(played, want) == 0 && under == want_under;
    printf("%s  %s\n      arrive %s\n      play   %s  under=%d\n", ok ? "ok  " : "FAIL", name, arrivals, played, under);
    if (!ok) {
        printf("      want   %s  under=%d\n", want, want_under);
        s_failed++;
    }
}

/* One long talk in which the link stalls for stall_blocks, then delivers everything
 * it held back. Checks the delay (recorded to played) at the end of the talk. */
static void test_delay(const char *name, int stall_at, int stall_blocks, int want_delay, int max_dropped)
{
    int sent = 0, delay = -1, dropped = 0;

    s_count = 0;
    jb_reset();
    for (int block = 0; block < 500; block++) {
        bool stalled = block >= stall_at && block < stall_at + stall_blocks;
        for (; !stalled && sent <= block; sent++) {
            if (s_count < RX_QUEUE_LEN) s_queue[s_count++] = (audio_packet_t){ .seq = (uint16_t)sent };
            else dropped++;
        }
        audio_packet_t pkt;
        bool underrun;
        if (jb_next(&pkt, &underrun)) delay = block - pkt.seq;
    }

    int ok = delay == want_delay && dropped <= max_dropped;
    printf("%s  %s\n      delay at the end %d ms, dropped %d\n", ok ? "ok  " : "FAIL", name, delay * BLOCK_MS, dropped);
    if (!ok) {
        printf("      want %d ms, at most %d dropped\n", want_delay * BLOCK_MS, max_dropped);
        s_failed++;
    }
}

int main(void)
{
    test("waits for 3, then plays steadily",
         "11111111", "--123456", 0);
    test("letting go of the button is not an underrun",
         "11111..............", "--12345------------", 0);
    test("a gap in the middle of a talk is one underrun",
         "11111.....11111", "--12345-----678", 1);
    test("bunched arrival, as over BLE, plays smoothly",
         "1.21.21.21.21", "--12345678901", 0);
    test("one late packet is covered by the buffer",
         "1111.21111", "--12345678", 0);
    test("a one-packet talk still plays, after 60 ms",
         "1...............", "---1------------", 0);
    test("a lost packet is one block of silence, not an underrun",
         "1111x11111", "--1234-678", 0);
    test("a second talk starts cleanly",
         "1111................1111....", "--1234----------------5678--", 0);

    const int normal = JB_START_PACKETS - 1;
    test_delay("no stall: normal delay",                      0, 0, normal, 0);
    test_delay("a 100 ms stall does not delay the rest",    100, 5, normal, 0);
    test_delay("a stall as the talk starts: same",            0, 7, normal, 0);
    test_delay("a stall that fills the queue: no run of drops", 100, 8, normal, 1);

    printf("%s\n", s_failed ? "FAILED" : "all passed");
    return s_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
