/** host.h - Host role: USB serial link and text protocol. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "common.h"

void host_task(void *arg);

/* protocol.c - pure functions, no I/O, easy to test */
typedef enum { PARSE_QUEUE, PARSE_LOCAL, PARSE_ERROR } parse_result_t;
parse_result_t protocol_parse(const char *line, command_t *cmd, char *reply, size_t reply_len);
int protocol_format_status(const status_t *st, char *buf, size_t len);
