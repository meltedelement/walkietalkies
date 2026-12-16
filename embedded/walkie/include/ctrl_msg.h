/**
 * ctrl_msg.h - board-to-board control messages and the floor.
 * Pure types (no FreeRTOS), shared by common.h and the arbiter.
 * Sent on the BLE control characteristic with write-with-response, so a
 * message is only lost if the link itself drops (see docs/talk-arbitration.md).
 */
#pragma once
#include <stdint.h>

typedef enum { ROLE_A, ROLE_B } board_role_t;   /* A = referee and BLE central */

/* Who may talk. A holds the only authoritative copy. */
typedef enum { FLOOR_IDLE, FLOOR_A, FLOOR_B } floor_owner_t;

typedef enum {
    CTRL_REQ   = 1,  /* B -> A: my button is down, may I talk?                  */
    CTRL_REL   = 2,  /* B -> A: my button is up                                 */
    CTRL_FLOOR = 3,  /* A -> B: the floor is now `floor`, or the answer to REQ  */
    /* 0x10 and up are relay messages (host commands, stats). */
    CTRL_CMD   = 0x10,  /* A -> B: a host command for board B. Fits the 3-byte
                         * message by reusing two fields: `floor` holds the
                         * cmd_type_t and `req_id` holds the value (0-255).
                         * PROPOSAL: agree this with the Host role.            */
} ctrl_type_t;

typedef struct __attribute__((packed)) {
    uint8_t type;    /* ctrl_type_t                                              */
    uint8_t floor;   /* FLOOR: the new owner. REQ and REL: unused               */
    uint8_t req_id;  /* REQ: id of this request (1-255). FLOOR: the id of the
                      * REQ it answers, or 0 for an unsolicited change. Lets B
                      * ignore an answer to a request it has already given up. */
} ctrl_msg_t;

_Static_assert(sizeof(ctrl_msg_t) == 3, "control message must be 3 bytes");
