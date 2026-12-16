/**
 * arbiter.c - Radio and control role. See arbiter.h and docs/talk-arbitration.md.
 *
 * Whoever presses first holds the floor until they release. Board A decides;
 * B asks. Every path ends back at FLOOR_IDLE: B's REL, a silent B (500 ms), the
 * optional talk limit, or the link dropping.
 */
#include <string.h>
#include "arbiter.h"
#include "config.h"

void arb_init(arbiter_t *a, board_role_t role)
{
    memset(a, 0, sizeof *a);
    a->role  = role;
    a->owner = FLOOR_IDLE;
}

bool arb_talking(const arbiter_t *a)
{
    return a->role == ROLE_A ? a->owner == FLOOR_A : a->granted;
}

static void send(arb_out_t *o, ctrl_type_t type, floor_owner_t floor, uint8_t req_id)
{
    o->has_msg    = true;
    o->msg.type   = (uint8_t)type;
    o->msg.floor  = (uint8_t)floor;
    o->msg.req_id = req_id;
}

/* A press that did not get the floor because the other board is talking. */
static void refuse(arbiter_t *a, arb_out_t *o)
{
    a->busy++;
    o->blink = true;
}

/* ---------- Board A: the referee ---------- */

static void a_take(arbiter_t *a, floor_owner_t who, uint32_t now)
{
    a->owner         = who;
    a->grant_ms      = now;
    a->last_audio_ms = now;   /* B gets 500 ms from the grant to start sending */
}

static void a_free(arbiter_t *a, arb_out_t *o)
{
    a->owner = FLOOR_IDLE;
    send(o, CTRL_FLOOR, FLOOR_IDLE, 0);
}

/* ---------- Events ---------- */

void arb_button(arbiter_t *a, bool pressed, uint32_t now, arb_out_t *o)
{
    memset(o, 0, sizeof *o);
    if (pressed == a->pressed) return;
    a->pressed = pressed;

    if (a->role == ROLE_A) {
        if (pressed) {
            if (!a->link) {
                o->blink = true;                 /* no link: blink only, not a refusal */
            } else if (a->owner == FLOOR_IDLE) {
                a_take(a, FLOOR_A, now);
                send(o, CTRL_FLOOR, FLOOR_A, 0);
            } else {
                refuse(a, o);                    /* B has the floor */
            }
        } else if (a->owner == FLOOR_A) {
            a_free(a, o);
        }
        return;
    }

    /* Board B */
    if (pressed) {
        if (!a->link) {
            o->blink = true;
            return;
        }
        a->req_id = (uint8_t)(a->req_id + 1);
        if (a->req_id == 0) a->req_id = 1;       /* 0 means "unsolicited" in FLOOR */
        a->requesting = true;
        a->req_ms     = now;
        send(o, CTRL_REQ, FLOOR_IDLE, a->req_id);
    } else if (a->requesting || a->granted) {
        a->requesting = false;                   /* stop at once, A hears about it */
        a->granted    = false;
        send(o, CTRL_REL, FLOOR_IDLE, 0);
    }
}

void arb_on_msg(arbiter_t *a, const ctrl_msg_t *m, uint32_t now, arb_out_t *o)
{
    memset(o, 0, sizeof *o);

    if (a->role == ROLE_A) {
        if (m->type == CTRL_REQ) {
            if (a->owner == FLOOR_A) {
                send(o, CTRL_FLOOR, FLOOR_A, m->req_id);      /* refused */
            } else {
                a_take(a, FLOOR_B, now);                      /* idle, or B asking again */
                send(o, CTRL_FLOOR, FLOOR_B, m->req_id);
            }
        } else if (m->type == CTRL_REL && a->owner == FLOOR_B) {
            a_free(a, o);
        }
        return;                                               /* anything else: ignore */
    }

    /* Board B: only FLOOR messages from A matter */
    if (m->type != CTRL_FLOOR) return;

    if (m->req_id != 0) {
        /* The answer to a REQ. Ignore it unless it answers our current one. */
        if (!a->requesting || m->req_id != a->req_id) return;
        a->requesting = false;
        a->owner = (floor_owner_t)m->floor;
        if (m->floor == FLOOR_B) {
            a->granted = a->pressed;   /* released while waiting: A already has our REL */
        } else {
            refuse(a, o);
        }
    } else {
        /* Unsolicited change from A. It can only take the floor away from us. */
        a->owner = (floor_owner_t)m->floor;
        if (m->floor != FLOOR_B) a->granted = false;
    }
}

void arb_on_audio(arbiter_t *a, uint32_t now)
{
    if (a->role == ROLE_A && a->owner == FLOOR_B) a->last_audio_ms = now;
}

void arb_on_link(arbiter_t *a, bool up, uint32_t now, arb_out_t *o)
{
    (void)now;
    memset(o, 0, sizeof *o);
    a->link = up;
    if (!up) {                          /* both boards reset to idle on their own */
        a->owner      = FLOOR_IDLE;
        a->granted    = false;
        a->requesting = false;
    }
}

void arb_tick(arbiter_t *a, uint32_t now, arb_out_t *o)
{
    memset(o, 0, sizeof *o);

    if (a->role == ROLE_A) {
        if (a->owner == FLOOR_B && (uint32_t)(now - a->last_audio_ms) > FLOOR_PEER_TIMEOUT_MS) {
            a_free(a, o);               /* B went silent without a REL */
        } else if (a->owner != FLOOR_IDLE && MAX_TALK_MS != 0 &&
                   (uint32_t)(now - a->grant_ms) > MAX_TALK_MS) {
            a_free(a, o);               /* held too long: release and press again */
        }
        return;
    }

    if (a->requesting && (uint32_t)(now - a->req_ms) > FLOOR_REQ_TIMEOUT_MS) {
        a->requesting = false;          /* A never answered */
        o->blink = true;
    }
}
