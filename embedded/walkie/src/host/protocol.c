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

/*
 * PARSE_QUEUE: cmd is filled, send it to the control task, then send reply.
 * PARSE_LOCAL: handled in the host task itself ("stress", "stats"); cmd.value
 *              holds on/off for stress, reply names the command.
 * PARSE_ERROR: reply holds "err <reason>".
 */
parse_result_t protocol_parse(const char *line, command_t *cmd, char *reply, size_t reply_len)
{
    char word[16] = {0}, arg[16] = {0};
    int n = sscanf(line, "%15s %15s", word, arg);
    if (n < 1) { snprintf(reply, reply_len, "err empty"); return PARSE_ERROR; }

    if (strcmp(word, "ptt") == 0 && n == 2 && parse_on_off(arg, &cmd->value)) {
        cmd->type = CMD_PTT;  snprintf(reply, reply_len, "ok");  return PARSE_QUEUE;
    }
    if (strcmp(word, "mute") == 0 && n == 2 && parse_on_off(arg, &cmd->value)) {
        cmd->type = CMD_MUTE; snprintf(reply, reply_len, "ok");  return PARSE_QUEUE;
    }
    if (strcmp(word, "vol") == 0 && n == 2 && parse_int(arg, 0, MAX_VOLUME, &cmd->value)) {
        cmd->type = CMD_VOL;  snprintf(reply, reply_len, "ok vol=%ld", (long)cmd->value); return PARSE_QUEUE;
    }
    if (strcmp(word, "ch") == 0 && n == 2 && parse_int(arg, 0, MAX_CHANNEL, &cmd->value)) {
        cmd->type = CMD_CH;   snprintf(reply, reply_len, "ok ch=%ld", (long)cmd->value);  return PARSE_QUEUE;
    }
    if (strcmp(word, "stress") == 0 && n == 2 && parse_on_off(arg, &cmd->value)) {
        snprintf(reply, reply_len, "stress"); return PARSE_LOCAL;
    }
    if (strcmp(word, "stats") == 0 && n == 1) {
        snprintf(reply, reply_len, "stats");  return PARSE_LOCAL;
    }

    snprintf(reply, reply_len, "err bad command");
    return PARSE_ERROR;
}

int protocol_format_status(const status_t *st, char *buf, size_t len)
{
    return snprintf(buf, len,
                    "st state=%s ch=%u vol=%u level=%u rx=%lu lost=%lu under=%lu over=%lu\n",
                    STATE_NAMES[st->state], st->ch, st->vol, st->level,
                    (unsigned long)st->rx, (unsigned long)st->lost,
                    (unsigned long)st->under, (unsigned long)st->over);
}
