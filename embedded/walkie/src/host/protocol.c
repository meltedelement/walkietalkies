/**
 * protocol.c - Host and evidence role.
 * Text protocol, one line per message (see docs/protocol.md).
 * Pure functions: no I/O, no queues.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "host.h"

static const char *STATE_NAMES[] = { "IDLE", "TX", "RX" };
static const char *FLOOR_NAMES[] = { "IDLE", "A", "B" };

static bool parse_on_off(const char *arg, int32_t *out)
{
    if (strcmp(arg, "on") == 0)  { *out = 1; return true; }
    if (strcmp(arg, "off") == 0) { *out = 0; return true; }
    return false;
}

static bool parse_int(const char *arg, int lo, int hi, int32_t *out)
{
    char *end;
    long v = strtol(arg, &end, 10);
    if (end == arg || *end != '\0' || v < lo || v > hi) return false;
    *out = (int32_t)v;
    return true;
}

static bool parse_board(const char *arg, board_t *out)
{
    if (strcmp(arg, "a") == 0 || strcmp(arg, "A") == 0) { *out = BOARD_A; return true; }
    if (strcmp(arg, "b") == 0 || strcmp(arg, "B") == 0) { *out = BOARD_B; return true; }
    return false;
}

/*
 * Commands are "<word> <board> [<arg>]", board is a or b:
 *   vol a 5   mute b on   stress a on   stats b
 *
 * `self` is the board the laptop is plugged into, normally A.
 *
 * PARSE_QUEUE: cmd is filled, send it to the control task, then send reply.
 *              Board A's vol/mute, and vol/mute/stress for board B, which
 *              A's control task relays over BLE. The host task checks the
 *              link first (only it knows the latest status).
 * PARSE_LOCAL: stress and stats for `self`, handled in the host task itself;
 *              cmd is filled (type CMD_STRESS or CMD_STATS).
 * PARSE_ERROR: reply holds "err <reason>". Includes stats for the other
 *              board (not relayed: plug the laptop into that board) and,
 *              on board B, anything for A (only A relays).
 */
parse_result_t protocol_parse(const char *line, board_t self, command_t *cmd, char *reply, size_t reply_len)
{
    char word[16] = {0}, board[16] = {0}, arg[16] = {0}, extra[2] = {0};
    int n = sscanf(line, "%15s %15s %15s %1s", word, board, arg, extra);
    if (n < 1) { snprintf(reply, reply_len, "err empty"); return PARSE_ERROR; }

    bool needs_arg;
    if      (strcmp(word, "vol") == 0)    { cmd->type = CMD_VOL;    needs_arg = true;  }
    else if (strcmp(word, "mute") == 0)   { cmd->type = CMD_MUTE;   needs_arg = true;  }
    else if (strcmp(word, "stress") == 0) { cmd->type = CMD_STRESS; needs_arg = true;  }
    else if (strcmp(word, "stats") == 0)  { cmd->type = CMD_STATS;  needs_arg = false; }
    else { snprintf(reply, reply_len, "err unknown command"); return PARSE_ERROR; }

    if (n < 2 || !parse_board(board, &cmd->target)) {
        snprintf(reply, reply_len, "err board must be a or b"); return PARSE_ERROR;
    }
    if (n != (needs_arg ? 3 : 2)) {
        snprintf(reply, reply_len, "err wrong number of arguments"); return PARSE_ERROR;
    }

    char b = cmd->target == BOARD_A ? 'a' : 'b';
    bool local = cmd->target == self;
    cmd->value = 0;

    if (!local && cmd->type == CMD_STATS) {
        /* A 1-2 kB report is not worth relaying over BLE in 20-byte pieces */
        snprintf(reply, reply_len, "err stats %c: plug the laptop into board %c", b, b - 'a' + 'A');
        return PARSE_ERROR;
    }
    if (!local && self == BOARD_B) {
        snprintf(reply, reply_len, "err only board A relays: plug the laptop into board A");
        return PARSE_ERROR;
    }
    switch (cmd->type) {
    case CMD_VOL:
        if (!parse_int(arg, 0, MAX_VOLUME, &cmd->value)) {
            snprintf(reply, reply_len, "err vol must be 0-%d", MAX_VOLUME); return PARSE_ERROR;
        }
        snprintf(reply, reply_len, "ok vol %c=%ld", b, (long)cmd->value);
        return PARSE_QUEUE;
    case CMD_MUTE:
        if (!parse_on_off(arg, &cmd->value)) {
            snprintf(reply, reply_len, "err mute must be on or off"); return PARSE_ERROR;
        }
        snprintf(reply, reply_len, "ok mute %c=%s", b, cmd->value ? "on" : "off");
        return PARSE_QUEUE;
    case CMD_STRESS:
        if (!parse_on_off(arg, &cmd->value)) {
            snprintf(reply, reply_len, "err stress must be on or off"); return PARSE_ERROR;
        }
        snprintf(reply, reply_len, "ok stress %c=%s", b, cmd->value ? "on" : "off");
        return local ? PARSE_LOCAL : PARSE_QUEUE;
    case CMD_STATS:
        snprintf(reply, reply_len, "ok stats %c", b);
        return PARSE_LOCAL;  /* only ever for self: checked above */
    }
    snprintf(reply, reply_len, "err unknown command");
    return PARSE_ERROR;
}

static int format_board(const board_status_t *s, char *buf, size_t len)
{
    return snprintf(buf, len,
                    "state=%s vol=%u mute=%s level=%u rx=%lu lost=%lu under=%lu over=%lu busy=%lu",
                    STATE_NAMES[s->state], s->vol, s->mute ? "on" : "off", s->level,
                    (unsigned long)s->rx, (unsigned long)s->lost,
                    (unsigned long)s->under, (unsigned long)s->over, (unsigned long)s->busy);
}

/*
 * st link=up floor=A | A state=TX vol=6 mute=off ... busy=0 | B state=RX ... busy=1 age=180
 * `self` is the board the laptop is plugged into. On A, B's section is
 * "B none" until B's counters have arrived at least once. On B (a laptop
 * plugged into B for testing), A's section is always "A none": only B sends
 * its counters over BLE, so B never has A's.
 * Needs a buffer of HOST_STATUS_MAX bytes. Returns the length written.
 */
int protocol_format_status(const status_t *st, board_t self, char *buf, size_t len)
{
    size_t used = 0;
#define APPEND(fn_call) do { int r_ = (fn_call); \
        if (r_ < 0 || (size_t)r_ >= len - used) { buf[len - 1] = '\0'; return (int)len - 1; } \
        used += (size_t)r_; } while (0)

    APPEND(snprintf(buf + used, len - used, "st link=%s floor=%s | A ",
                    st->link ? "up" : "down", FLOOR_NAMES[st->floor]));
    if (self == BOARD_A) {
        APPEND(format_board(&st->a, buf + used, len - used));
    } else {
        APPEND(snprintf(buf + used, len - used, "none"));
    }
    if (st->b_valid) {
        APPEND(snprintf(buf + used, len - used, " | B "));
        APPEND(format_board(&st->b, buf + used, len - used));
        if (self == BOARD_A) {
            APPEND(snprintf(buf + used, len - used, " age=%lu", (unsigned long)st->b_age_ms));
        }
        APPEND(snprintf(buf + used, len - used, "\n"));
    } else {
        APPEND(snprintf(buf + used, len - used, " | B none\n"));
    }
#undef APPEND
    return (int)used;
}
