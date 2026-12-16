/** seq_track.c - Radio role. See seq_track.h. */
#include <string.h>
#include "config.h"
#include "seq_track.h"

void seq_init(seq_tracker_t *t)
{
    memset(t, 0, sizeof *t);
}

void seq_on_packet(seq_tracker_t *t, uint16_t seq, uint32_t now_ms)
{
    bool quiet = t->have && (uint32_t)(now_ms - t->last_ms) > SEQ_SILENCE_MS;
    t->last_ms = now_ms;

    if (!t->have || quiet) {            /* new burst or restarted sender: new baseline */
        t->have     = true;
        t->expected = (uint16_t)(seq + 1);
        return;
    }

    uint16_t gap = (uint16_t)(seq - t->expected);   /* wraps correctly at 65535 */

    if (gap == 0) {
        t->expected = (uint16_t)(seq + 1);
    } else if (gap <= SEQ_MAX_GAP) {
        t->lost    += gap;
        t->expected = (uint16_t)(seq + 1);
    } else if (gap >= (uint16_t)(UINT16_MAX + 1 - SEQ_MAX_GAP)) {
        t->late++;                      /* just behind: duplicate or late, ignore */
    } else {
        t->resyncs++;                   /* far away: sender restarted, not loss */
        t->expected = (uint16_t)(seq + 1);
    }
}
