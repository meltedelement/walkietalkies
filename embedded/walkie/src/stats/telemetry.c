/**
 * telemetry.c - Host and evidence role.
 * What MQTT sends, and where it waits while the broker is unreachable.
 * Pure functions: no I/O, no FreeRTOS calls.
 */
#include <stdarg.h>
#include <stdio.h>
#include "telemetry.h"

void telemetry_push(telemetry_buf_t *b, const telemetry_sample_t *s)
{
    if (b->count == TELEMETRY_BUF_LEN) {
        telemetry_pop(b);
        b->dropped++;
    }
    b->item[(b->head + b->count) % TELEMETRY_BUF_LEN] = *s;
    b->count++;
}

const telemetry_sample_t *telemetry_oldest(const telemetry_buf_t *b)
{
    return b->count ? &b->item[b->head] : NULL;
}

void telemetry_pop(telemetry_buf_t *b)
{
    if (!b->count) return;
    b->head = (b->head + 1) % TELEMETRY_BUF_LEN;
    b->count--;
}

/* Append at *used; false once the text no longer fits */
static bool append(char *buf, size_t len, size_t *used, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int r = vsnprintf(buf + *used, len - *used, fmt, args);
    va_end(args);
    if (r < 0 || (size_t)r >= len - *used) return false;
    *used += (size_t)r;
    return true;
}

static bool append_board(char *buf, size_t len, size_t *used, const char *name,
                         const board_status_t *s)
{
    return append(buf, len, used,
                  ",\"%s\":{\"state\":%d,\"vol\":%u,\"mute\":%d,\"level\":%u,\"rx\":%lu,"
                  "\"lost\":%lu,\"under\":%lu,\"over\":%lu,\"busy\":%lu}",
                  name, (int)s->state, s->vol, s->mute ? 1 : 0, s->level,
                  (unsigned long)s->rx, (unsigned long)s->lost, (unsigned long)s->under,
                  (unsigned long)s->over, (unsigned long)s->busy);
}

int telemetry_json(const telemetry_sample_t *s, int64_t unix_s, uint32_t dropped,
                   char *buf, size_t len)
{
    size_t used = 0;
    const status_t *st = &s->st;

    if (len == 0) return -1;
    if (!append(buf, len, &used, "{\"uptime\":%lu,\"link\":%d,\"floor\":%d,\"dropped\":%lu",
                (unsigned long)s->taken_s, st->link ? 1 : 0, (int)st->floor,
                (unsigned long)dropped)) return -1;
    if (unix_s > 0 && !append(buf, len, &used, ",\"ts\":%lld", (long long)unix_s)) return -1;
    if (!append_board(buf, len, &used, "a", &st->a)) return -1;
    /* B's numbers only once they have arrived: no made-up zeros on the graph */
    if (st->b_valid) {
        if (!append_board(buf, len, &used, "b", &st->b)) return -1;
        if (!append(buf, len, &used, ",\"b_age_ms\":%lu", (unsigned long)st->b_age_ms)) return -1;
    }
    if (!append(buf, len, &used, "}")) return -1;
    return (int)used;
}
