/**
 * control_task.c - Radio and control role.
 * Debounces the PTT button, runs the talk arbiter (docs/talk-arbitration.md),
 * applies host commands (own board) or relays them (board B), and publishes
 * the latest status. Core 1, priority 5.
 *
 * One pass every CONTROL_PERIOD_MS:
 *   commands -> messages from the other board -> button -> link -> audio seen
 *   -> arbiter timeouts -> drive audio / LED -> publish status.
 *
 * The same source runs on both boards. Board A is the referee and the board
 * the laptop is plugged into; board B is built with -DBOARD_IS_B.
 */
#include "common.h"
#include "config.h"
#include "pins.h"
#include "arbiter.h"
#include "audio.h"
#include "radio.h"
#include "control.h"
#include "stats.h"

#ifdef BOARD_IS_B
#define THIS_ROLE   ROLE_B
#define THIS_BOARD  BOARD_B
#else
#define THIS_ROLE   ROLE_A
#define THIS_BOARD  BOARD_A
#endif

static arbiter_t s_arb;
static uint8_t   s_volume = DEFAULT_VOLUME;
static bool      s_muted;
static bool      s_stress;
static bool      s_talking;
static radio_state_t s_state = STATE_IDLE;
static uint32_t  s_blink_until;   /* LED blinks until this time (ms), 0 = not blinking */
static uint32_t  s_blink_start;
static uint32_t  s_last_rx;       /* radio_rx_count() at the previous pass */

/* Board A: B's latest counters, as relayed over BLE. Board B: when it last sent them. */
static board_status_t s_b;
static bool      s_b_valid;
static uint32_t  s_b_last_ms;
static uint32_t  s_status_tx_ms;

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

/* The host parser already range-checks, but this task owns the state, so it
 * enforces the limits itself rather than trusting whatever is on the queue. */
static uint8_t clamp_u8(int32_t v, uint8_t max)
{
    if (v < 0)   return 0;
    if (v > max) return max;
    return (uint8_t)v;
}

static uint16_t sat_u16(uint32_t v) { return v > UINT16_MAX ? UINT16_MAX : (uint16_t)v; }

/* ---------- Acting on arbiter output ---------- */

static void handle_out(const arb_out_t *o, uint32_t now)
{
    if (o->has_msg) radio_send_ctrl(&o->msg);  /* full queue: dropped, never wait */
    if (o->blink) {
        s_blink_start = now;
        s_blink_until = now + LED_BLINK_MS;
    }
}

/* ---------- Host commands ---------- */

/* A command for this board. */
static void apply_local(const command_t *cmd)
{
    switch (cmd->type) {
    case CMD_VOL:    s_volume = clamp_u8(cmd->value, MAX_VOLUME); playback_set_volume(s_volume); break;
    case CMD_MUTE:   s_muted  = cmd->value != 0;                                                break;
    case CMD_STRESS: s_stress = cmd->value != 0; stress_set(s_stress);                          break;
    case CMD_STATS:  break;   /* answered by the host task on the board the laptop is on; never relayed */
    }
}

/* A command for the other board: send it over the link (board A only; B has
 * no laptop, so nothing is ever addressed to A on B). See CTRL_CMD in ctrl_msg.h. */
static void relay(const command_t *cmd)
{
    if (cmd->type == CMD_STATS) return;   /* the host answers it itself; B never gets one */

    ctrl_frame_t f = {0};
    f.cmd = (cmd_msg_t){
        .type  = CTRL_CMD,
        .cmd   = (uint8_t)cmd->type,
        .value = clamp_u8(cmd->value, UINT8_MAX),
    };
    radio_send_ctrl(&f.msg);   /* same 3 bytes */
}

static void apply_command(const command_t *cmd)
{
    if (cmd->target == THIS_BOARD) apply_local(cmd);
    else if (THIS_ROLE == ROLE_A)  relay(cmd);
}

/* ---------- One pass of each input ---------- */

static void drain_commands(void)
{
    command_t cmd;
    while (xQueueReceive(g_cmd_queue, &cmd, 0) == pdTRUE) apply_command(&cmd);
}

/* B's counters, relayed here for the laptop's status line (board A only). */
static void on_status_msg(const status_msg_t *m, uint32_t now)
{
    s_b = (board_status_t){
        .state = (radio_state_t)(m->state_mute & 0x3),
        .vol   = m->vol,
        .mute  = (m->state_mute & 0x4) != 0,
        .level = m->level,
        .rx    = m->rx,
        .lost  = m->lost,
        .under = m->under,
        .over  = m->over,
        .busy  = m->busy,
    };
    s_b_valid   = true;
    s_b_last_ms = now;
}

static void drain_ctrl_messages(uint32_t now)
{
    ctrl_frame_t f;
    while (xQueueReceive(g_ctrl_rx_queue, &f, 0) == pdTRUE) {
        switch (f.type) {
        case CTRL_CMD:
            if (THIS_ROLE == ROLE_B) {           /* relayed by A: apply as our own */
                command_t cmd = { .target = THIS_BOARD, .type = (cmd_type_t)f.cmd.cmd, .value = f.cmd.value };
                apply_local(&cmd);
            }
            break;
        case CTRL_STATUS:
            if (THIS_ROLE == ROLE_A) on_status_msg(&f.status, now);
            break;
        default: {                               /* REQ, REL, FLOOR: the arbiter's */
            arb_out_t out;
            arb_on_msg(&s_arb, &f.msg, now, &out);
            handle_out(&out, now);
        }
        }
    }
}

/* Board B: send our counters to A, STATUS_RELAY_MS apart. Dropped if the link is
 * down or the queue is full; the next one is only 200 ms away. */
static void send_status_to_a(const board_status_t *own, uint32_t now)
{
    if (THIS_ROLE != ROLE_B || !s_arb.link) return;
    if ((uint32_t)(now - s_status_tx_ms) < STATUS_RELAY_MS) return;
    s_status_tx_ms = now;

    status_msg_t m = {
        .type       = CTRL_STATUS,
        .state_mute = (uint8_t)((own->state & 0x3) | (own->mute ? 0x4 : 0)),
        .vol        = own->vol,
        .level      = own->level,
        .rx         = own->rx,
        .lost       = own->lost,
        .under      = sat_u16(own->under),
        .over       = sat_u16(own->over),
        .busy       = sat_u16(own->busy),
    };
    radio_send_status(&m);
}

static void check_link(uint32_t now)
{
    bool up = radio_link_up();
    if (up != s_arb.link) {
        arb_out_t out;
        arb_on_link(&s_arb, up, now, &out);
        handle_out(&out, now);
    }
}

/* Audio arriving from the other board: A uses it to notice a silent B. */
static void check_audio(uint32_t now)
{
    uint32_t rx = radio_rx_count();
    if (rx != s_last_rx) {
        s_last_rx = rx;
        arb_on_audio(&s_arb, now);
    }
}

/* ---------- Outputs ---------- */

static bool blink_phase_on(uint32_t now)
{
    if (s_blink_until == 0) return false;
    if ((int32_t)(now - s_blink_until) >= 0) { s_blink_until = 0; return false; }
    return ((now - s_blink_start) / LED_BLINK_HALF_MS) % 2 == 0;
}

static void drive_outputs(uint32_t now)
{
    s_talking = arb_talking(&s_arb);

    if (s_talking)              s_state = STATE_TX;
    else if (radio_rx_active()) s_state = STATE_RX;
    else                        s_state = STATE_IDLE;

    capture_set_tx(s_talking);
    playback_set_mute(s_muted || s_talking);  /* no feedback while talking */
    led_set(s_talking || blink_phase_on(now));
}

static void publish_status(uint32_t now)
{
    board_status_t own = {
        .state = s_state,
        .vol   = s_volume,
        .mute  = s_muted,
        .level = capture_level(),
        .rx    = radio_rx_count(),
        .lost  = radio_lost_count(),
        .under = playback_underruns(),
        .over  = capture_overruns(),
        .busy  = s_arb.busy,
    };
    status_t st = {
        .link  = s_arb.link,
        .floor = s_arb.owner,
    };
    /* This board's numbers go in the slot for its own letter. Board A's laptop
     * shows both: B's arrive over BLE (`b_valid` stays false until the first
     * ones do, and `b_age_ms` says how stale they are). B has no laptop; its
     * status is only kept for completeness and sent on to A. */
    if (THIS_ROLE == ROLE_A) {
        st.a        = own;
        st.b        = s_b;
        st.b_valid  = s_b_valid;
        st.b_age_ms = s_b_valid ? (uint32_t)(now - s_b_last_ms) : 0;
    } else {
        st.b       = own;
        st.b_valid = true;
        send_status_to_a(&own, now);
    }
    xQueueOverwrite(g_status_queue, &st);  /* host always reads the latest */
}

void control_task(void *arg)
{
    (void)arg;
    bool debounce_pending = false;
    TickType_t debounce_until = 0;

    arb_init(&s_arb, THIS_ROLE);
    playback_set_volume(s_volume);

    for (;;) {
        /* Sleep until a command arrives, or time out every CONTROL_PERIOD_MS */
        command_t first;
        if (xQueueReceive(g_cmd_queue, &first, pdMS_TO_TICKS(CONTROL_PERIOD_MS)) == pdTRUE) {
            apply_command(&first);
        }
        drain_commands();

        uint32_t now = now_ms();
        drain_ctrl_messages(now);
        check_link(now);

        /* Edge from the ISR: restart the debounce window */
        if (ulTaskNotifyTake(pdTRUE, 0) > 0) {
            debounce_pending = true;
            debounce_until = xTaskGetTickCount() + pdMS_TO_TICKS(DEBOUNCE_MS);
        }
        if (debounce_pending && (int32_t)(xTaskGetTickCount() - debounce_until) >= 0) {
            debounce_pending = false;
            arb_out_t out;
            arb_button(&s_arb, gpio_get_level(PIN_PTT) == 0, now, &out);  /* pressed = pulled to GND */
            handle_out(&out, now);
        }

        check_audio(now);
        arb_out_t out;
        arb_tick(&s_arb, now, &out);
        handle_out(&out, now);

        drive_outputs(now);
        publish_status(now);
    }
}
