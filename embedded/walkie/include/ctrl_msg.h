/**
 * ctrl_msg.h - board-to-board control messages and the floor.
 * Pure types (no FreeRTOS), shared by common.h and the arbiter.
 * Sent on the BLE control characteristic (A to B: write with response, B to A:
 * notification), so a message is only lost if the link itself drops
 * (see docs/talk-arbitration.md).
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum { ROLE_A, ROLE_B } board_role_t;   /* A = referee and BLE central */

/* Who may talk. A holds the only authoritative copy. */
typedef enum { FLOOR_IDLE, FLOOR_A, FLOOR_B } floor_owner_t;

typedef enum {
    CTRL_REQ   = 1,  /* B -> A: my button is down, may I talk?                  */
    CTRL_REL   = 2,  /* B -> A: my button is up                                 */
    CTRL_FLOOR = 3,  /* A -> B: the floor is now `floor`, or the answer to REQ  */
    /* 0x10 and up are relay messages (host commands, stats). */
    CTRL_CMD   = 0x10,  /* A -> B: a host command for board B, a cmd_msg_t:
                         * which command, and its value (0-255). Only CMD_VOL,
                         * CMD_MUTE and CMD_STRESS are relayed; "stats" is
                         * answered by the host task on the board the laptop is
                         * plugged into and never crosses the link.            */
    CTRL_STATUS = 0x11, /* B -> A: B's counters, a status_msg_t (19 bytes)      */
} ctrl_type_t;

typedef struct __attribute__((packed)) {
    uint8_t type;    /* ctrl_type_t                                              */
    uint8_t floor;   /* FLOOR: the new owner. REQ and REL: unused               */
    uint8_t req_id;  /* REQ: id of this request (1-255). FLOOR: the id of the
                      * REQ it answers, or 0 for an unsolicited change. Lets B
                      * ignore an answer to a request it has already given up. */
} ctrl_msg_t;

_Static_assert(sizeof(ctrl_msg_t) == 3, "control message must be 3 bytes");

/* CTRL_CMD read by what its fields mean. The same 3 bytes as ctrl_msg_t, so
 * nothing on the wire changes; it only gives the bytes sensible names. */
typedef struct __attribute__((packed)) {
    uint8_t type;    /* CTRL_CMD                                     */
    uint8_t cmd;     /* cmd_type_t: CMD_VOL, CMD_MUTE or CMD_STRESS  */
    uint8_t value;   /* 0-255                                        */
} cmd_msg_t;

_Static_assert(sizeof(cmd_msg_t) == sizeof(ctrl_msg_t), "same size as ctrl_msg_t");
_Static_assert(offsetof(cmd_msg_t, cmd)   == offsetof(ctrl_msg_t, floor),  "cmd shares floor's byte");
_Static_assert(offsetof(cmd_msg_t, value) == offsetof(ctrl_msg_t, req_id), "value shares req_id's byte");

/* B's counters for the laptop's status line, sent B -> A about 5 times a second.
 * 19 bytes: with the 3-byte ATT header it fills the 23-byte default BLE packet,
 * so no MTU negotiation is needed. The small counters saturate at 65535 instead
 * of wrapping (they should all be 0 or close to it; rx and lost are 32-bit). */
typedef struct __attribute__((packed)) {
    uint8_t  type;        /* CTRL_STATUS                                        */
    uint8_t  state_mute;  /* bits 0-1: radio_state_t (0 idle, 1 tx, 2 rx); bit 2: mute */
    uint8_t  vol;
    uint16_t level;
    uint32_t rx;
    uint32_t lost;
    uint16_t under;
    uint16_t over;
    uint16_t busy;
} status_msg_t;

_Static_assert(sizeof(status_msg_t) == 19, "status message must be 19 bytes");

/* What the queues and the BLE characteristic carry: any one message. The first
 * byte is always the type. */
#define CTRL_FRAME_MAX 20   /* largest payload that fits one default BLE packet (MTU 23 - 3) */

typedef union {
    uint8_t      type;
    ctrl_msg_t   msg;       /* CTRL_REQ, CTRL_REL, CTRL_FLOOR */
    cmd_msg_t    cmd;       /* CTRL_CMD (same 3 bytes, read by meaning) */
    status_msg_t status;    /* CTRL_STATUS */
    uint8_t      raw[CTRL_FRAME_MAX];
} ctrl_frame_t;

/* Bytes on the wire for a message of this type, or 0 if the type is unknown. */
static inline size_t ctrl_frame_len(uint8_t type)
{
    switch (type) {
    case CTRL_REQ: case CTRL_REL: case CTRL_FLOOR: case CTRL_CMD: return sizeof(ctrl_msg_t);
    case CTRL_STATUS:                                              return sizeof(status_msg_t);
    default:                                                       return 0;
    }
}
