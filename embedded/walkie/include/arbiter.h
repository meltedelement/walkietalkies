/**
 * arbiter.h - Radio and control role. Who may talk: "first to press holds the
 * channel until they release" (docs/talk-arbitration.md).
 *
 * Pure logic with no FreeRTOS or hardware, so it is tested on a laptop
 * (embedded/tests/arbiter_sim). Both boards run it:
 *   Board A is the referee: it owns the floor and answers B's requests.
 *   Board B asks A (REQ), may talk only after A grants it, tells A when done.
 * The control task feeds it events and acts on what comes back in arb_out_t.
 * Every call produces at most one message to send.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ctrl_msg.h"

typedef struct {
    bool       has_msg;   /* send `msg` to the other board                   */
    ctrl_msg_t msg;
    bool       blink;     /* blink the LED: a press that did not get the floor */
} arb_out_t;

typedef struct {
    board_role_t  role;
    bool          link;          /* BLE link to the other board is up           */
    bool          pressed;       /* debounced button state                      */
    floor_owner_t owner;         /* A: authoritative. B: last value A told us   */
    uint32_t      busy;          /* presses refused because the other talks     */

    /* Board B */
    bool          requesting;    /* REQ sent, no answer yet                     */
    bool          granted;       /* A granted this press: we may talk           */
    uint8_t       req_id;
    uint32_t      req_ms;

    /* Board A */
    uint32_t      grant_ms;      /* when the current owner took the floor       */
    uint32_t      last_audio_ms; /* last audio seen from B (or the grant)       */
} arbiter_t;

void arb_init(arbiter_t *a, board_role_t role);

/* Debounced button change (true = pressed). Ignored if it is not a change. */
void arb_button(arbiter_t *a, bool pressed, uint32_t now_ms, arb_out_t *out);

/* A control message arrived from the other board. */
void arb_on_msg(arbiter_t *a, const ctrl_msg_t *m, uint32_t now_ms, arb_out_t *out);

/* An audio packet arrived from the other board (A uses it to detect a silent B). */
void arb_on_audio(arbiter_t *a, uint32_t now_ms);

/* BLE link went up or down. Down: both boards go idle and stop talking. */
void arb_on_link(arbiter_t *a, bool up, uint32_t now_ms, arb_out_t *out);

/* Call regularly (every 10 ms or so): timeouts. */
void arb_tick(arbiter_t *a, uint32_t now_ms, arb_out_t *out);

/* Are we allowed to transmit right now? Capture runs only while this is true. */
bool arb_talking(const arbiter_t *a);
