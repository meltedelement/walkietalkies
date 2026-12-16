/**
 * sim.c - host-side test of the control task (see README.md).
 *
 * The real control_task.c and arbiter.c are compiled against stub FreeRTOS headers. The stub
 * xQueueReceive() is the clock: it advances a fake millisecond counter and
 * calls the scenario script on every tick, which can press the button, queue
 * commands and check the outputs the task has produced so far.
 *
 * Every scenario runs in a forked child so the task's static state starts
 * fresh each time.
 */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "common.h"
#include "config.h"
#include "audio.h"
#include "radio.h"
#include "control.h"
#include "stats.h"

/* ---------- Fake world ---------- */

static uint32_t now_ms;
static uint32_t end_ms;
static void   (*script)(uint32_t ms);
static jmp_buf  done;
static int      failures;

static int      button = 1;            /* 1 = released (pull-up), 0 = pressed */
static uint32_t notify;                /* what the ISR would have counted     */
static command_t cmdq[16];
static int      cmd_n;
static ctrl_frame_t ctrl_in[16];       /* messages "from the other board"     */
static int      ctrl_in_n;
static ctrl_msg_t ctrl_out[32];        /* messages the task sent to it        */
static int      ctrl_out_n;
static status_msg_t status_out[64];    /* status messages the task sent (board B) */
static int      status_out_n;
static bool     link_up = true;
static bool     stress_on;

static status_t last_status;
static int      status_writes;

/* What the control task did to the other roles */
static bool    cap_tx, cap_tx_ever, pb_muted, led_on, rx_active;
static uint8_t pb_vol;
static uint16_t fake_level;
static uint32_t fake_rx, fake_lost, fake_under, fake_over;

/* Handles are never dereferenced by the stubs, they only need to be non-NULL */
QueueHandle_t g_tx_queue     = (QueueHandle_t)1;
QueueHandle_t g_rx_queue     = (QueueHandle_t)2;
QueueHandle_t g_cmd_queue    = (QueueHandle_t)3;
QueueHandle_t g_status_queue = (QueueHandle_t)4;
QueueHandle_t g_ctrl_tx_queue = (QueueHandle_t)5;
QueueHandle_t g_ctrl_rx_queue = (QueueHandle_t)6;
TaskHandle_t  g_capture_task, g_playback_task, g_control_task;

/* ---------- Test actions, called from scripts ---------- */

static void press(void)   { button = 0; notify++; }   /* what the ISR does */
static void release(void) { button = 1; notify++; }
static void send_to(board_t target, cmd_type_t type, int32_t value)
{
    cmdq[cmd_n++] = (command_t){ .target = target, .type = type, .value = value };
}
__attribute__((unused)) static void send(cmd_type_t type, int32_t value) { send_to(BOARD_A, type, value); }

static void from_peer(ctrl_type_t type, uint8_t floor, uint8_t req_id)
{
    ctrl_in[ctrl_in_n++] = (ctrl_frame_t){ .msg = { .type = (uint8_t)type, .floor = floor, .req_id = req_id } };
}
__attribute__((unused)) static void from_peer_status(status_msg_t m)
{
    m.type = CTRL_STATUS;
    ctrl_in[ctrl_in_n++] = (ctrl_frame_t){ .status = m };
}

/* Last message the task sent, or NULL */
static const ctrl_msg_t *last_out(void) { return ctrl_out_n ? &ctrl_out[ctrl_out_n - 1] : NULL; }

#define AT(t)        if (ms == (t))
#define CHECK(c)     do { if (!(c)) { printf("    FAIL t=%ums: %s\n", (unsigned)ms, #c); failures++; } } while (0)

/* ---------- Stubs for FreeRTOS and the other roles ---------- */

static void tick(void)
{
    now_ms++;
    if (now_ms >= end_ms) longjmp(done, 1);
    if (script) script(now_ms);
}

static BaseType_t pop_cmd(void *buf)
{
    memcpy(buf, &cmdq[0], sizeof(command_t));
    memmove(&cmdq[0], &cmdq[1], (size_t)(--cmd_n) * sizeof(command_t));
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *buf, TickType_t ticks)
{
    if (q == g_ctrl_rx_queue) {                      /* never waits in this task */
        if (!ctrl_in_n) return pdFALSE;
        memcpy(buf, &ctrl_in[0], sizeof(ctrl_frame_t));
        memmove(&ctrl_in[0], &ctrl_in[1], (size_t)(--ctrl_in_n) * sizeof(ctrl_frame_t));
        return pdTRUE;
    }
    if (cmd_n) return pop_cmd(buf);
    for (TickType_t i = 0; i < ticks; i++) {
        tick();
        if (cmd_n) return pop_cmd(buf);
    }
    return pdFALSE;
}

BaseType_t sim_queue_overwrite(QueueHandle_t q, const void *item)
{
    (void)q;
    memcpy(&last_status, item, sizeof(status_t));
    status_writes++;
    return pdTRUE;
}

TickType_t xTaskGetTickCount(void) { return now_ms; }

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks)
{
    (void)ticks;
    uint32_t n = notify;
    if (clear) notify = 0;
    return n;
}

int gpio_get_level(gpio_num_t pin) { (void)pin; return button; }

void     capture_set_tx(bool on)        { cap_tx = on; if (on) cap_tx_ever = true; }
void     playback_set_volume(uint8_t v) { pb_vol = v; }
void     playback_set_mute(bool m)      { pb_muted = m; }
uint16_t capture_level(void)            { return fake_level; }
uint32_t capture_overruns(void)         { return fake_over; }
uint32_t playback_underruns(void)       { return fake_under; }
uint32_t radio_rx_count(void)           { return fake_rx; }
uint32_t radio_lost_count(void)         { return fake_lost; }
bool     radio_rx_active(void)          { return rx_active; }
void     led_set(bool on)               { led_on = on; }
bool     radio_link_up(void)            { return link_up; }
void     stress_set(bool on)            { stress_on = on; }
bool     radio_send_status(const status_msg_t *m)
{
    if (status_out_n < 64) status_out[status_out_n++] = *m;
    return true;
}
bool     radio_send_ctrl(const ctrl_msg_t *m)
{
    if (ctrl_out_n < 32) ctrl_out[ctrl_out_n++] = *m;
    return true;
}

/* ---------- Scenarios ---------- */

#ifndef BOARD_IS_B   /* ---- built as board A (the default) ---- */

static void s_defaults(uint32_t ms)
{
    AT(30) {
        CHECK(last_status.a.state == STATE_IDLE);
        CHECK(last_status.a.vol == DEFAULT_VOLUME && pb_vol == DEFAULT_VOLUME);
        CHECK(!cap_tx && !pb_muted && !led_on);
        CHECK(last_status.link && last_status.floor == FLOOR_IDLE);
        CHECK(status_writes > 0);
    }
}

static void s_press_release(uint32_t ms)
{
    AT(100) press();
    AT(115) { CHECK(last_status.a.state == STATE_IDLE); CHECK(!led_on); }   /* still settling   */
    AT(135) {                                                               /* 20 ms + a poll   */
        CHECK(last_status.a.state == STATE_TX && last_status.floor == FLOOR_A);
        CHECK(cap_tx);  CHECK(pb_muted);  CHECK(led_on);
        CHECK(last_out() && last_out()->type == CTRL_FLOOR && last_out()->floor == FLOOR_A);
    }
    AT(300) release();
    AT(315) { CHECK(last_status.a.state == STATE_TX); }                     /* release debounced too */
    AT(335) {
        CHECK(last_status.a.state == STATE_IDLE && last_status.floor == FLOOR_IDLE);
        CHECK(!cap_tx); CHECK(!pb_muted); CHECK(!led_on);
        CHECK(last_out() && last_out()->type == CTRL_FLOOR && last_out()->floor == FLOOR_IDLE);
    }
}

static void s_bounce(uint32_t ms)
{
    AT(100) press();
    AT(103) release();
    AT(105) press();
    AT(108) release();
    AT(111) press();                                          /* settles pressed */
    AT(125) { CHECK(last_status.a.state == STATE_IDLE); }     /* window restarted by every edge */
    AT(150) { CHECK(last_status.a.state == STATE_TX); CHECK(led_on); }
}

static void s_glitch(uint32_t ms)
{
    AT(100) press();
    AT(105) release();                                        /* shorter than the debounce time */
    AT(200) {
        CHECK(last_status.a.state == STATE_IDLE);
        CHECK(!cap_tx_ever);                                  /* never transmitted, not even briefly */
        CHECK(!led_on);
        CHECK(ctrl_out_n == 0);                               /* and A told nobody anything */
    }
}

static void s_held_at_boot(uint32_t ms)
{
    AT(60) { CHECK(last_status.a.state == STATE_TX); CHECK(cap_tx); CHECK(led_on); }
}

static void s_commands(uint32_t ms)
{
    AT(50)  send(CMD_VOL, 7);
    AT(70)  { CHECK(pb_vol == 7 && last_status.a.vol == 7); }
    AT(80)  send(CMD_VOL, 99);
    AT(100) { CHECK(pb_vol == MAX_VOLUME && last_status.a.vol == MAX_VOLUME); }   /* clamped */
    AT(110) send(CMD_VOL, -5);
    AT(130) { CHECK(pb_vol == 0 && last_status.a.vol == 0); }

    AT(200) send(CMD_MUTE, 1);
    AT(220) { CHECK(pb_muted && last_status.a.mute); }
    AT(230) press();
    AT(280) { CHECK(last_status.a.state == STATE_TX); CHECK(pb_muted); }
    AT(300) release();
    AT(350) { CHECK(last_status.a.state == STATE_IDLE); CHECK(pb_muted); }        /* mute outlives PTT */
    AT(360) send(CMD_MUTE, 0);
    AT(380) { CHECK(!pb_muted && !last_status.a.mute); }
}

static void s_stress_local(uint32_t ms)
{
    AT(50)  send(CMD_STRESS, 1);
    AT(70)  { CHECK(stress_on); }
    AT(80)  send(CMD_STRESS, 0);
    AT(100) { CHECK(!stress_on); }
}

static void s_relay_to_b(uint32_t ms)
{
    AT(50)  send_to(BOARD_B, CMD_VOL, 4);
    AT(70)  {
        CHECK(ctrl_out_n == 1);
        CHECK(last_out() && last_out()->type == CTRL_CMD);
        CHECK(last_out() && last_out()->floor == CMD_VOL && last_out()->req_id == 4);
        CHECK(pb_vol == DEFAULT_VOLUME && last_status.a.vol == DEFAULT_VOLUME);  /* A's own volume untouched */
    }
    AT(80)  send_to(BOARD_B, CMD_MUTE, 1);
    AT(100) {
        CHECK(ctrl_out_n == 2 && ctrl_out[1].type == CTRL_CMD && ctrl_out[1].floor == CMD_MUTE);
        CHECK(!pb_muted);
    }
    AT(110) send_to(BOARD_B, CMD_STRESS, 1);
    AT(130) { CHECK(ctrl_out_n == 3 && ctrl_out[2].floor == CMD_STRESS); CHECK(!stress_on); }
}

static void s_receive(uint32_t ms)
{
    AT(50)  rx_active = true;
    AT(70)  { CHECK(last_status.a.state == STATE_RX); CHECK(!led_on); CHECK(!pb_muted); }
    AT(100) press();
    AT(150) { CHECK(last_status.a.state == STATE_TX); CHECK(pb_muted); }        /* TX wins over RX */
    AT(200) release();
    AT(250) { CHECK(last_status.a.state == STATE_RX); CHECK(!pb_muted); }
    AT(260) rx_active = false;
    AT(280) { CHECK(last_status.a.state == STATE_IDLE); }
}

static void s_status_fields(uint32_t ms)
{
    AT(5)  { fake_level = 412; fake_rx = 1250; fake_lost = 3; fake_under = 0; fake_over = 0; }
    AT(50) {
        CHECK(last_status.a.level == 412);
        CHECK(last_status.a.rx == 1250);
        CHECK(last_status.a.lost == 3);
        CHECK(last_status.a.under == 0 && last_status.a.over == 0);
    }
    AT(60) { fake_under = 2; fake_over = 1; }
    AT(80) { CHECK(last_status.a.under == 2 && last_status.a.over == 1); }      /* latest value wins */
    AT(90) { CHECK(status_writes >= 8); }                                      /* ~100 writes per second */
}

/* ---------- Arbitration through the control task ---------- */

static void s_b_has_floor(uint32_t ms)          /* hold B, press A: A is refused */
{
    AT(50)  from_peer(CTRL_REQ, 0, 1);
    AT(70)  {
        CHECK(last_status.floor == FLOOR_B);
        CHECK(last_out() && last_out()->type == CTRL_FLOOR && last_out()->floor == FLOOR_B && last_out()->req_id == 1);
        CHECK(last_status.a.state == STATE_IDLE);                               /* A listens */
    }
    AT(100) press();
    AT(150) {
        CHECK(!cap_tx && !cap_tx_ever);                                         /* A did not start talking */
        CHECK(last_status.a.busy == 1);
        CHECK(led_on);                                                          /* refused: LED blinks */
        CHECK(last_status.floor == FLOOR_B);
    }
    AT(500) { CHECK(!led_on); }                                                 /* blink is brief */
    AT(520) from_peer(CTRL_REL, 0, 0);
    AT(540) { CHECK(last_status.floor == FLOOR_IDLE); }
}

static void s_b_silent(uint32_t ms)             /* B vanishes while holding the floor */
{
    AT(50)  from_peer(CTRL_REQ, 0, 1);
    AT(70)  { CHECK(last_status.floor == FLOOR_B); }
    AT(400) { CHECK(last_status.floor == FLOOR_B); }                            /* inside the 500 ms */
    AT(700) { CHECK(last_status.floor == FLOOR_IDLE); }                         /* freed, no REL needed */
}

static void s_b_audio_keeps_floor(uint32_t ms)  /* audio from B counts as alive */
{
    AT(50)  from_peer(CTRL_REQ, 0, 1);
    if (ms >= 60 && ms % 100 == 0) fake_rx++;                                   /* packets keep coming */
    AT(900) { CHECK(last_status.floor == FLOOR_B); }
}

static void s_link_down(uint32_t ms)
{
    AT(100) press();
    AT(150) { CHECK(cap_tx && last_status.floor == FLOOR_A); }
    AT(200) link_up = false;
    AT(230) {
        CHECK(!cap_tx);                                                         /* talking stops at once */
        CHECK(last_status.floor == FLOOR_IDLE && !last_status.link);
    }
}

static void s_no_link_press(uint32_t ms)
{
    AT(100) { link_up = false; }
    AT(120) press();
    AT(170) {
        CHECK(!cap_tx && !cap_tx_ever);
        CHECK(led_on);                                                          /* blink only ... */
        CHECK(last_status.a.busy == 0);                                         /* ... not a refusal */
        CHECK(ctrl_out_n == 0);
    }
}

/* ---------- B's counters arriving over BLE ---------- */

static void s_relay_wire_bytes(uint32_t ms)      /* the exact bytes sent to B: 10 <cmd> <value> */
{
    AT(50) send_to(BOARD_B, CMD_VOL, 4);
    AT(70) {
        static const uint8_t want[3] = { 0x10, CMD_VOL, 4 };
        CHECK(ctrl_out_n == 1 && memcmp(&ctrl_out[0], want, 3) == 0);
        CHECK(sizeof(ctrl_msg_t) == 3);
    }
}

static void s_stats_b_not_relayed(uint32_t ms)   /* the host answers stats itself: nothing crosses the link */
{
    AT(50)  send_to(BOARD_B, CMD_STATS, 0);
    AT(100) { CHECK(ctrl_out_n == 0); }
    AT(110) send_to(BOARD_B, CMD_VOL, 2);        /* other commands for B still go */
    AT(140) { CHECK(ctrl_out_n == 1 && ctrl_out[0].floor == CMD_VOL); }
}

static void s_b_status(uint32_t ms)
{
    AT(30)  { CHECK(!last_status.b_valid); }                                     /* nothing yet: "B none" */
    AT(50)  from_peer_status((status_msg_t){ .state_mute = STATE_RX | 0x4, .vol = 4, .level = 77,
                                             .rx = 900, .lost = 5, .under = 2, .over = 1, .busy = 3 });
    AT(70)  {
        CHECK(last_status.b_valid);
        CHECK(last_status.b.state == STATE_RX && last_status.b.mute && last_status.b.vol == 4);
        CHECK(last_status.b.level == 77 && last_status.b.rx == 900 && last_status.b.lost == 5);
        CHECK(last_status.b.under == 2 && last_status.b.over == 1 && last_status.b.busy == 3);
        CHECK(last_status.b_age_ms <= 30);
        CHECK(last_status.a.vol == DEFAULT_VOLUME && !last_status.a.mute);       /* A's own numbers untouched */
    }
    AT(370) { CHECK(last_status.b_age_ms >= 300 && last_status.b_age_ms <= 340); }   /* it ages */
    AT(400) from_peer_status((status_msg_t){ .vol = 6, .rx = 1000 });
    AT(420) { CHECK(last_status.b.vol == 6 && last_status.b.rx == 1000 && !last_status.b.mute);
              CHECK(last_status.b_age_ms <= 40); }                               /* and a new one resets the age */
}

static void s_b_status_survives_link_drop(uint32_t ms)
{
    AT(50)  from_peer_status((status_msg_t){ .vol = 3, .rx = 10 });
    AT(100) link_up = false;
    AT(300) {
        CHECK(!last_status.link);
        CHECK(last_status.b_valid && last_status.b.vol == 3);                    /* last known values stay */
        CHECK(last_status.b_age_ms >= 200);                                      /* but are visibly stale   */
    }
}

#else                /* ---- built as board B (-DBOARD_IS_B) ---- */

static void sb_counters(uint32_t ms)
{
    AT(5)    { fake_level = 412; fake_rx = 1250; fake_lost = 3; fake_under = 70000; fake_over = 1; }
    AT(1050) {
        CHECK(status_out_n >= 4 && status_out_n <= 6);                           /* about 5 per second */
        const status_msg_t *m = &status_out[status_out_n - 1];
        CHECK(m->type == CTRL_STATUS && m->vol == DEFAULT_VOLUME && m->state_mute == STATE_IDLE);
        CHECK(m->level == 412 && m->rx == 1250 && m->lost == 3);
        CHECK(m->under == UINT16_MAX);                                           /* saturates, never wraps */
        CHECK(m->over == 1 && m->busy == 0);
    }
}

static void sb_no_link(uint32_t ms)
{
    AT(1)    link_up = false;
    AT(1050) { CHECK(status_out_n == 0); CHECK(!last_status.link); }
}

static void sb_relayed_commands(uint32_t ms)
{
    AT(50)  from_peer(CTRL_CMD, CMD_VOL, 4);
    AT(60)  from_peer(CTRL_CMD, CMD_MUTE, 1);
    AT(80)  { CHECK(pb_vol == 4 && pb_muted); CHECK(last_status.b.vol == 4 && last_status.b.mute); }
    AT(500) {
        CHECK(status_out_n >= 1);
        const status_msg_t *m = &status_out[status_out_n - 1];
        CHECK(m->vol == 4 && (m->state_mute & 0x4));                             /* A sees them in B's counters */
    }
    AT(520) from_peer(CTRL_CMD, CMD_VOL, 200);
    AT(540) { CHECK(pb_vol == MAX_VOLUME); }                                     /* clamped on B too */
}

static void sb_state_bits(uint32_t ms)
{
    AT(50)  rx_active = true;
    AT(450) {
        const status_msg_t *m = &status_out[status_out_n - 1];
        CHECK((m->state_mute & 0x3) == STATE_RX && !(m->state_mute & 0x4));
    }
}

static uint8_t req;
static void sb_press_asks_a(uint32_t ms)      /* B must ask A, and talk only once A says yes */
{
    AT(100) press();
    AT(150) {
        CHECK(last_out() && last_out()->type == CTRL_REQ);
        CHECK(!cap_tx);                                                          /* not talking yet */
        req = last_out() ? last_out()->req_id : 0;
    }
    AT(160) from_peer(CTRL_FLOOR, FLOOR_B, req);
    AT(190) { CHECK(cap_tx && pb_muted && led_on); CHECK(last_status.b.state == STATE_TX); }
    AT(300) release();
    AT(350) { CHECK(!cap_tx); CHECK(last_out() && last_out()->type == CTRL_REL); }
}

#endif

typedef struct {
    const char *name;
    void      (*script)(uint32_t);
    uint32_t    end_ms;
    bool        held_at_boot;
} scenario_t;

static const scenario_t SCENARIOS[] = {
#ifndef BOARD_IS_B
    { "defaults after boot",               s_defaults,           100, false },
    { "press and release, 20 ms debounce", s_press_release,      400, false },
    { "contact bounce settles pressed",    s_bounce,             200, false },
    { "glitch shorter than debounce",      s_glitch,             250, false },
    { "button held at boot",               s_held_at_boot,       100, true  },
    { "volume and mute commands",          s_commands,           400, false },
    { "stress command on board A",         s_stress_local,       150, false },
    { "commands for B are relayed",        s_relay_to_b,         200, false },
    { "RX state and TX priority",          s_receive,            300, false },
    { "status fields and overwrite",       s_status_fields,      100, false },
    { "B holds the floor, A refused",      s_b_has_floor,        600, false },
    { "B goes silent, floor freed",        s_b_silent,           800, false },
    { "audio from B keeps the floor",      s_b_audio_keeps_floor, 1000, false },
    { "link drops while talking",          s_link_down,          300, false },
    { "press with no link only blinks",    s_no_link_press,      300, false },
    { "relayed command bytes on the wire", s_relay_wire_bytes,   100, false },
    { "stats for B is never relayed",      s_stats_b_not_relayed, 200, false },
    { "B's counters arrive and age",       s_b_status,           450, false },
    { "B's counters stale after link drop", s_b_status_survives_link_drop, 350, false },
#else
    { "B sends its counters 5 per second", sb_counters,         1100, false },
    { "B sends nothing with no link",      sb_no_link,          1100, false },
    { "B applies commands relayed by A",   sb_relayed_commands,  600, false },
    { "B reports its state in the counters", sb_state_bits,      500, false },
    { "B asks A before talking",           sb_press_asks_a,      400, false },
#endif
};

static int run_scenario(const scenario_t *s)
{
    script = s->script;
    end_ms = s->end_ms;
    if (s->held_at_boot) {            /* ptt_isr_init() notifies once after configuring the pin */
        button = 0;
        notify = 1;
    }
    if (setjmp(done) == 0) control_task(NULL);
    return failures;
}

int main(void)
{
    int total = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (size_t i = 0; i < sizeof SCENARIOS / sizeof SCENARIOS[0]; i++) {
        printf("%s\n", SCENARIOS[i].name);
        pid_t pid = fork();
        if (pid == 0) {
            int fails = run_scenario(&SCENARIOS[i]);
            _exit(fails > 100 ? 100 : fails);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int bad = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        printf("  %s\n", bad ? "FAILED" : "ok");
        total += bad;
    }
    printf("\n%s\n", total ? "SOME CHECKS FAILED" : "all control scenarios pass");
    return total ? 1 : 0;
}
