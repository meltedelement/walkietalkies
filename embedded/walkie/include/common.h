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
#include "ctrl_msg.h"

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

/* ---------- Host -> control commands (command queue) ----------
 *
 * The laptop is plugged into board A only. Every command names the board it
 * is for: A's control task applies BOARD_A commands itself and forwards
 * BOARD_B commands to B over the BLE link. PTT is the physical buttons only.
 */

typedef enum {
    BOARD_A,
    BOARD_B,
} board_t;

typedef enum {
    CMD_VOL,     /* value: 0-10                                        */
    CMD_MUTE,    /* value: 1 = on, 0 = off                             */
    CMD_STRESS,  /* value: 1 = on, 0 = off (only queued for board B)   */
    CMD_STATS,   /* value unused         (only queued for board B)     */
} cmd_type_t;

typedef struct {
    board_t    target;
    cmd_type_t type;
    int32_t    value;
} command_t;

/* ---------- Control -> host status (length-1 queue, xQueueOverwrite) ----------
 *
 * One combined status for both boards. A's control task fills `a` from its
 * own values and copies B's latest counters (relayed over BLE) into `b`.
 */

typedef enum {
    STATE_IDLE,
    STATE_TX,
    STATE_RX,
} radio_state_t;

/* Same three values as the arbiter's floor_owner_t (ctrl_msg.h): one enum, so
 * common.h and arbiter.h can be included together. */
typedef floor_owner_t floor_t;       /* see docs/talk-arbitration.md */       /* see docs/talk-arbitration.md */

typedef struct {
    radio_state_t state;
    uint8_t  vol;
    bool     mute;
    uint16_t level;  /* mic level, peak of last block              */
    uint32_t rx;     /* audio packets received from the other board */
    uint32_t lost;   /* packets missing from the sequence          */
    uint32_t under;  /* playback underruns (played silence)        */
    uint32_t over;   /* capture overruns (TX queue was full)       */
    uint32_t busy;   /* PTT presses refused because the floor was taken */
} board_status_t;

typedef struct {
    bool           link;      /* BLE link between the boards is up            */
    floor_t        floor;     /* who has the channel (A's copy is the real one) */
    board_status_t a;
    board_status_t b;         /* only meaningful when b_valid                   */
    bool           b_valid;   /* false until B's counters have arrived once     */
    uint32_t       b_age_ms;  /* how old B's counters are                       */
} status_t;

/* ---------- Queue and task handles, created in main.c ---------- */

extern QueueHandle_t g_tx_queue;      /* capture -> radio,   audio_packet_t */
extern QueueHandle_t g_rx_queue;      /* radio -> playback,  audio_packet_t */
extern QueueHandle_t g_cmd_queue;     /* host -> control,    command_t      */
extern QueueHandle_t g_status_queue;  /* control -> host,    status_t (len 1) */
extern QueueHandle_t g_ctrl_tx_queue; /* control -> radio,   ctrl_msg_t: to the other board */
extern QueueHandle_t g_ctrl_rx_queue; /* radio -> control,   ctrl_msg_t: from the other board */

extern TaskHandle_t g_capture_task;
extern TaskHandle_t g_playback_task;
extern TaskHandle_t g_control_task;
