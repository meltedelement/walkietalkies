/** stats.h - run-time stats, stress mode and timing pins. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

void stats_task(void *arg);
#define STATS_REPORT_MAX 2048                  /* ~50 bytes a task, room for the BLE tasks */
size_t stats_report(char *buf, size_t len);   /* for the host "stats" command */

void stress_task(void *arg);
void stress_set(bool on);

typedef enum { TIMING_CAPTURE, TIMING_PLAYBACK, TIMING_COUNT } timing_ch_t;
void timing_init(void);
void timing_block_start(timing_ch_t ch);  /* pin high + record period    */
void timing_block_end(timing_ch_t ch);    /* pin low  + record work time */
size_t timing_report(char *buf, size_t len);  /* once per stats period: starts the next one */
