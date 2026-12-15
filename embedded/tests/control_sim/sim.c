/**
 * sim.c - host-side test of the control task (see README.md).
 *
 * The real control_task.c is compiled against stub FreeRTOS headers. The stub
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

static status_t last_status;
static int      status_writes;

/* What the control task did to the other roles */
static bool    cap_tx, cap_tx_ever, pb_muted, led_on, rx_active;
static uint8_t pb_vol, radio_ch;
static uint16_t fake_level;
static uint32_t fake_rx, fake_lost, fake_under, fake_over;

/* Handles are never dereferenced by the stubs, they only need to be non-NULL */
QueueHandle_t g_tx_queue     = (QueueHandle_t)1;
QueueHandle_t g_rx_queue     = (QueueHandle_t)2;
QueueHandle_t g_cmd_queue    = (QueueHandle_t)3;
QueueHandle_t g_status_queue = (QueueHandle_t)4;
TaskHandle_t  g_capture_task, g_playback_task, g_control_task;

/* ---------- Test actions, called from scripts ---------- */

static void press(void)   { button = 0; notify++; }   /* what the ISR does */
static void release(void) { button = 1; notify++; }
static void send(cmd_type_t type, int32_t value)
{
    cmdq[cmd_n++] = (command_t){ .type = type, .value = value };
}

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
    (void)q;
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
void     radio_set_channel(uint8_t ch)  { radio_ch = ch; }
uint32_t radio_rx_count(void)           { return fake_rx; }
uint32_t radio_lost_count(void)         { return fake_lost; }
bool     radio_rx_active(void)          { return rx_active; }
void     led_set(bool on)               { led_on = on; }

/* ---------- Scenarios ---------- */

static void s_defaults(uint32_t ms)
{
    AT(30) {
        CHECK(last_status.state == STATE_IDLE);
        CHECK(last_status.vol == DEFAULT_VOLUME && pb_vol == DEFAULT_VOLUME);
        CHECK(last_status.ch == DEFAULT_CHANNEL && radio_ch == DEFAULT_CHANNEL);
        CHECK(!cap_tx && !pb_muted && !led_on);
        CHECK(status_writes > 0);
    }
}

static void s_press_release(uint32_t ms)
{
    AT(100) press();
    AT(115) { CHECK(last_status.state == STATE_IDLE); CHECK(!led_on); }   /* still settling   */
    AT(135) {                                                             /* 20 ms + a poll   */
        CHECK(last_status.state == STATE_TX);
        CHECK(cap_tx);  CHECK(pb_muted);  CHECK(led_on);
    }
    AT(300) release();
    AT(315) { CHECK(last_status.state == STATE_TX); }                     /* release debounced too */
    AT(335) {
        CHECK(last_status.state == STATE_IDLE);
        CHECK(!cap_tx); CHECK(!pb_muted); CHECK(!led_on);
    }
}

static void s_bounce(uint32_t ms)
{
    AT(100) press();
    AT(103) release();
    AT(105) press();
    AT(108) release();
    AT(111) press();                                          /* settles pressed */
    AT(125) { CHECK(last_status.state == STATE_IDLE); }       /* window restarted by every edge */
    AT(150) { CHECK(last_status.state == STATE_TX); CHECK(led_on); }
}

static void s_glitch(uint32_t ms)
{
    AT(100) press();
    AT(105) release();                                        /* shorter than the debounce time */
    AT(200) {
        CHECK(last_status.state == STATE_IDLE);
        CHECK(!cap_tx_ever);                                  /* never transmitted, not even briefly */
        CHECK(!led_on);
    }
}

static void s_held_at_boot(uint32_t ms)
{
    AT(60) { CHECK(last_status.state == STATE_TX); CHECK(cap_tx); CHECK(led_on); }
}

static void s_commands(uint32_t ms)
{
    AT(50)  send(CMD_VOL, 7);
    AT(70)  { CHECK(pb_vol == 7 && last_status.vol == 7); }
    AT(80)  send(CMD_VOL, 99);
    AT(100) { CHECK(pb_vol == MAX_VOLUME && last_status.vol == MAX_VOLUME); }   /* clamped */
    AT(110) send(CMD_VOL, -5);
    AT(130) { CHECK(pb_vol == 0 && last_status.vol == 0); }
    AT(140) send(CMD_CH, 3);
    AT(160) { CHECK(radio_ch == 3 && last_status.ch == 3); }
    AT(170) send(CMD_CH, 42);
    AT(190) { CHECK(radio_ch == MAX_CHANNEL && last_status.ch == MAX_CHANNEL); }

    AT(200) send(CMD_MUTE, 1);
    AT(220) { CHECK(pb_muted); }
    AT(230) press();
    AT(280) { CHECK(last_status.state == STATE_TX); CHECK(pb_muted); }
    AT(300) release();
    AT(350) { CHECK(last_status.state == STATE_IDLE); CHECK(pb_muted); }       /* mute outlives PTT */
    AT(360) send(CMD_MUTE, 0);
    AT(380) { CHECK(!pb_muted); }
}

static void s_host_ptt(uint32_t ms)
{
    AT(50)  send(CMD_PTT, 1);
    AT(70)  { CHECK(last_status.state == STATE_TX); CHECK(cap_tx); CHECK(pb_muted); CHECK(led_on); }
    AT(200) send(CMD_PTT, 0);
    AT(220) { CHECK(last_status.state == STATE_IDLE); CHECK(!cap_tx); CHECK(!led_on); }

    /* Button and host both hold PTT: transmitting until both let go */
    AT(300) press();
    AT(350) { CHECK(last_status.state == STATE_TX); }
    AT(360) send(CMD_PTT, 1);
    AT(400) release();
    AT(450) { CHECK(last_status.state == STATE_TX); }
    AT(460) send(CMD_PTT, 0);
    AT(480) { CHECK(last_status.state == STATE_IDLE); }
}

static void s_receive(uint32_t ms)
{
    AT(50)  rx_active = true;
    AT(70)  { CHECK(last_status.state == STATE_RX); CHECK(!led_on); CHECK(!pb_muted); }
    AT(100) press();
    AT(150) { CHECK(last_status.state == STATE_TX); CHECK(pb_muted); }        /* TX wins over RX */
    AT(200) release();
    AT(250) { CHECK(last_status.state == STATE_RX); CHECK(!pb_muted); }
    AT(260) rx_active = false;
    AT(280) { CHECK(last_status.state == STATE_IDLE); }
}

static void s_status_fields(uint32_t ms)
{
    AT(5)  { fake_level = 412; fake_rx = 1250; fake_lost = 3; fake_under = 0; fake_over = 0; }
    AT(50) {
        CHECK(last_status.level == 412);
        CHECK(last_status.rx == 1250);
        CHECK(last_status.lost == 3);
        CHECK(last_status.under == 0 && last_status.over == 0);
    }
    AT(60) { fake_under = 2; fake_over = 1; }
    AT(80) { CHECK(last_status.under == 2 && last_status.over == 1); }       /* latest value wins */
    AT(90) { CHECK(status_writes >= 8); }                                    /* ~100 writes per second */
}

typedef struct {
    const char *name;
    void      (*script)(uint32_t);
    uint32_t    end_ms;
    bool        held_at_boot;
} scenario_t;

static const scenario_t SCENARIOS[] = {
    { "defaults after boot",              s_defaults,      100, false },
    { "press and release, 20 ms debounce", s_press_release, 400, false },
    { "contact bounce settles pressed",   s_bounce,        200, false },
    { "glitch shorter than debounce",     s_glitch,        250, false },
    { "button held at boot",              s_held_at_boot,  100, true  },
    { "volume, channel, mute commands",   s_commands,      400, false },
    { "host PTT and button combined",     s_host_ptt,      500, false },
    { "RX state and TX priority",         s_receive,       300, false },
    { "status fields and overwrite",      s_status_fields, 100, false },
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
