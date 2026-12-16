/** test_seq.c - the loss counter (see README.md). */
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "seq_track.h"

static int failures;
static const char *scenario;
#define CHECK(c) do { if (!(c)) { printf("    FAIL [%s]: %s\n", scenario, #c); failures++; } } while (0)

static seq_tracker_t T;
static uint32_t now;

static void begin(const char *name) { scenario = name; seq_init(&T); now = 1000; }
static void rx(uint16_t seq)        { seq_on_packet(&T, seq, now); now += BLOCK_MS; }
static void rx_range(uint16_t from, int n) { for (int i = 0; i < n; i++) rx((uint16_t)(from + i)); }

static void t_clean(void)
{
    begin("1000 packets in order");
    rx_range(0, 1000);
    CHECK(T.lost == 0 && T.late == 0 && T.resyncs == 0);
}

static void t_wrap(void)
{
    begin("wraparound at 65535");
    rx_range(65500, 100);                 /* 65500 .. 65535, 0 .. 63 */
    CHECK(T.lost == 0 && T.resyncs == 0);
    rx(65);                               /* 64 missing, across the wrap */
    CHECK(T.lost == 1);
}

static void t_loss(void)
{
    begin("one lost packet");
    rx_range(0, 10); rx_range(11, 10);
    CHECK(T.lost == 1);

    begin("burst of five lost");
    rx_range(0, 10); rx_range(15, 10);
    CHECK(T.lost == 5);

    begin("two separate losses");
    rx_range(0, 5); rx_range(6, 5); rx_range(13, 5);
    CHECK(T.lost == 1 + 2);
}

static void t_gap_limit(void)
{
    begin("gap of exactly SEQ_MAX_GAP is loss");
    rx_range(0, 10);                      /* expected 10 */
    rx((uint16_t)(10 + SEQ_MAX_GAP));
    CHECK(T.lost == SEQ_MAX_GAP && T.resyncs == 0);

    begin("gap of SEQ_MAX_GAP + 1 is a restart, not loss");
    rx_range(0, 10);
    rx((uint16_t)(10 + SEQ_MAX_GAP + 1));
    CHECK(T.lost == 0 && T.resyncs == 1);
    rx((uint16_t)(10 + SEQ_MAX_GAP + 2));  /* and counting carries on from the new point */
    CHECK(T.lost == 0);
}

static void t_duplicate_and_late(void)
{
    begin("duplicate is ignored");
    rx_range(0, 6); rx(5); rx(6);
    CHECK(T.lost == 0 && T.late == 1);

    begin("late packet: one loss, one late");
    rx(0); rx(1); rx(3); rx(2); rx(4);
    CHECK(T.lost == 1 && T.late == 1);
}

static void t_restart(void)
{
    begin("sender switched off and on (quiet gap, seq back to 0)");
    rx_range(0, 700);
    now += 3000;
    rx_range(0, 100);
    CHECK(T.lost == 0 && T.resyncs == 0);

    begin("restart with no quiet gap, far jump");
    rx_range(0, 700);
    rx(0);
    CHECK(T.lost == 0 && T.resyncs == 1);

    begin("restart with no quiet gap, low seq: counted as late, never as loss");
    rx_range(0, 20);
    rx_range(0, 20);                       /* replays 0..19 */
    CHECK(T.lost == 0 && T.late == 20);
    rx(20);
    CHECK(T.lost == 0);
}

static void t_bursts(void)
{
    begin("push-to-talk bursts: seq continues across the silence");
    rx_range(0, 100);
    now += 2000;
    rx_range(100, 100);
    CHECK(T.lost == 0 && T.resyncs == 0);

    begin("silence shorter than the limit still counts a gap");
    rx_range(0, 10);
    now += 100;                            /* 100 ms quiet, 5 packets missing */
    rx_range(15, 10);
    CHECK(T.lost == 5);
}

static void t_long_outage(void)
{
    begin("outage longer than SEQ_SILENCE_MS is not counted (by design)");
    rx_range(0, 10);                       /* expected 10 */
    now += SEQ_SILENCE_MS + 100;           /* radio dead for over half a second */
    rx(40);                                /* 30 packets never seen ... */
    CHECK(T.lost == 0);                    /* ... but a long outage looks like a new burst */
}

static uint32_t rng;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

static void t_random(uint32_t seed)
{
    char name[48]; snprintf(name, sizeof name, "random run, seed %u", (unsigned)seed);
    begin(name); rng = seed * 7919u + 3;

    uint16_t seq = (uint16_t)rnd();        /* any start, wraps in some runs */
    uint32_t dropped = 0;
    int run_left = 0, consec = 0;
    const int max_consec = SEQ_SILENCE_MS / BLOCK_MS - 1;   /* stay under the quiet limit */
    rx(seq++);                             /* the first packet is the baseline */
    for (int i = 0; i < 20000; i++) {
        bool drop = false;
        if (run_left > 0) { drop = true; run_left--; }
        else if (rnd() % 50 == 0) { drop = true; run_left = (int)(rnd() % 10); }   /* runs of 1..10 */
        if (drop && consec >= max_consec) drop = false;     /* adjacent runs must not add up to a silence */
        if (drop) { dropped++; consec++; now += BLOCK_MS; }
        else      { consec = 0; rx(seq); }
        seq++;
    }
    CHECK(T.lost <= dropped);              /* drops after the last received packet are unseen */
    CHECK(dropped - T.lost <= 10);
    CHECK(T.late == 0 && T.resyncs == 0);
}

int main(void)
{
    t_clean(); t_wrap(); t_loss(); t_gap_limit(); t_duplicate_and_late();
    t_restart(); t_bursts(); t_long_outage();
    for (uint32_t s = 1; s <= 20; s++) t_random(s);
    printf("%s\n", failures ? "SOME CHECKS FAILED" : "all loss-counting checks pass");
    return failures ? 1 : 0;
}
