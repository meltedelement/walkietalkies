/**
 * seq_track.h - Radio role. Counts lost audio packets from their sequence
 * numbers. Pure logic (no FreeRTOS, no hardware) so it is tested on a laptop:
 * embedded/tests/seq_sim.
 *
 * Rules (the numbers are in config.h):
 *   - The first packet, and the first packet after SEQ_SILENCE_MS of quiet,
 *     only sets the starting point. Nothing is lost "before" it. This covers a
 *     new push-to-talk burst and a sender that was switched off and on.
 *   - A forward gap of 1..SEQ_MAX_GAP is that many lost packets.
 *   - A bigger forward jump is not loss: the sender restarted. Resync, count it
 *     in `resyncs`.
 *   - A packet just behind the expected one is a duplicate or arrived late.
 *     Count it in `late`; do not move the expected number.
 * A reordered packet therefore shows once as lost (when its successor arrives)
 * and once as late. BLE delivers in order, so `late` should stay 0.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool     have;      /* a starting point exists                           */
    uint16_t expected;  /* the seq the next packet should carry              */
    uint32_t last_ms;   /* when the previous packet arrived                  */
    uint32_t lost;      /* packets missing from the sequence                 */
    uint32_t late;      /* duplicates and packets that arrived out of order  */
    uint32_t resyncs;   /* jumps too big to be loss (sender restarted)       */
} seq_tracker_t;

void seq_init(seq_tracker_t *t);
void seq_on_packet(seq_tracker_t *t, uint16_t seq, uint32_t now_ms);
