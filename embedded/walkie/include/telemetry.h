/** telemetry.h - offline buffer and JSON for MQTT. Pure functions, tested in tests/telemetry_sim. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "common.h"
#include "config.h"

#define TELEMETRY_JSON_MAX 640  /* both boards with every counter at its maximum: ~450 */

typedef struct {
    status_t st;
    uint32_t taken_s;  /* seconds since boot */
} telemetry_sample_t;

/* Ring buffer: when full, the oldest sample makes room. Zero-initialise. One task only. */
typedef struct {
    telemetry_sample_t item[TELEMETRY_BUF_LEN];
    size_t   head;     /* oldest */
    size_t   count;
    uint32_t dropped;  /* samples overwritten before they could be sent */
} telemetry_buf_t;

void telemetry_push(telemetry_buf_t *b, const telemetry_sample_t *s);
const telemetry_sample_t *telemetry_oldest(const telemetry_buf_t *b);  /* NULL if empty */
void telemetry_pop(telemetry_buf_t *b);

/*
 * unix_s: wall-clock time the sample was taken, 0 if the clock is not set yet
 * (then there is no "ts" field). Returns the length, or -1 if it does not fit.
 */
int telemetry_json(const telemetry_sample_t *s, int64_t unix_s, uint32_t dropped,
                   char *buf, size_t len);
