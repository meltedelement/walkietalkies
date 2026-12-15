/**
 * common.h - interfaces shared by every role.
 *
 * Agree on this file together before splitting up. After that, each role
 * only touches its own folder under src/ and tests against fake data on
 * the other side of a queue.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

/* ---------- Audio packet (ESP-NOW payload, 166 bytes, every 20 ms) ---------- */

#define ADPCM_DATA_BYTES 160 /* 320 samples x 4 bits, low nibble first */

typedef struct __attribute__((packed)) {
    uint16_t seq;        /* packet counter; a gap means lost packets          */
    int16_t  predictor;  /* ADPCM decoder start value (packet decodes alone)  */
    uint8_t  index;      /* ADPCM step index                                  */
    uint8_t  channel;    /* talk channel 0-9; receivers ignore other channels */
    uint8_t  data[ADPCM_DATA_BYTES];
} audio_packet_t;

_Static_assert(sizeof(audio_packet_t) == 166, "audio packet must be 166 bytes");

/* ---------- Host -> control commands (command queue) ---------- */

typedef enum {
    CMD_PTT,    /* value: 1 = on, 0 = off */
    CMD_VOL,    /* value: 0-10            */
    CMD_CH,     /* value: 0-9             */
    CMD_MUTE,   /* value: 1 = on, 0 = off */
} cmd_type_t;

typedef struct {
    cmd_type_t type;
    int32_t    value;
} command_t;

/* ---------- Control -> host status (length-1 queue, xQueueOverwrite) ---------- */

typedef enum {
    STATE_IDLE,
    STATE_TX,
    STATE_RX,
} radio_state_t;

typedef struct {
    radio_state_t state;
    uint8_t  ch;
    uint8_t  vol;
    uint16_t level;  /* mic level, peak of last block           */
    uint32_t rx;     /* packets received on our channel         */
    uint32_t lost;   /* packets missing from the sequence       */
    uint32_t under;  /* playback underruns (played silence)     */
    uint32_t over;   /* capture overruns (TX queue was full)    */
} status_t;

/* ---------- Queue and task handles, created in main.c ---------- */

extern QueueHandle_t g_tx_queue;      /* capture -> radio,   audio_packet_t */
extern QueueHandle_t g_rx_queue;      /* radio -> playback,  audio_packet_t */
extern QueueHandle_t g_cmd_queue;     /* host -> control,    command_t      */
extern QueueHandle_t g_status_queue;  /* control -> host,    status_t (len 1) */

extern TaskHandle_t g_capture_task;
extern TaskHandle_t g_playback_task;
extern TaskHandle_t g_control_task;
