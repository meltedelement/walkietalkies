/**
 * control_task.c - Radio and control role.
 * State machine IDLE -> TX -> IDLE and IDLE -> RX. Debounces the PTT button,
 * applies host commands, publishes the latest status. Core 1, priority 5.
 */
#include "common.h"
#include "config.h"
#include "pins.h"
#include "audio.h"
#include "radio.h"
#include "control.h"

static radio_state_t s_state = STATE_IDLE;
static uint8_t s_volume  = DEFAULT_VOLUME;
static uint8_t s_channel = DEFAULT_CHANNEL;
static bool    s_muted;
static bool    s_button_ptt;
static bool    s_host_ptt;

/* The host parser already range-checks, but this task owns the state, so it
 * enforces the limits itself rather than trusting whatever is on the queue. */
static uint8_t clamp_u8(int32_t v, uint8_t max)
{
    if (v < 0)   return 0;
    if (v > max) return max;
    return (uint8_t)v;
}

static void apply_command(const command_t *cmd)
{
    switch (cmd->type) {
    case CMD_PTT:  s_host_ptt = cmd->value != 0;                   break;
    case CMD_VOL:  s_volume   = clamp_u8(cmd->value, MAX_VOLUME);  break;
    case CMD_CH:   s_channel  = clamp_u8(cmd->value, MAX_CHANNEL); break;
    case CMD_MUTE: s_muted    = cmd->value != 0;                   break;
    }
    playback_set_volume(s_volume);
    radio_set_channel(s_channel);
}

static void update_state(void)
{
    bool tx = s_button_ptt || s_host_ptt;

    if (tx)                     s_state = STATE_TX;
    else if (radio_rx_active()) s_state = STATE_RX;
    else                        s_state = STATE_IDLE;

    capture_set_tx(tx);
    playback_set_mute(s_muted || tx);  /* no feedback while talking */
    led_set(tx);
}

static void publish_status(void)
{
    status_t st = {
        .state = s_state,
        .ch    = s_channel,
        .vol   = s_volume,
        .level = capture_level(),
        .rx    = radio_rx_count(),
        .lost  = radio_lost_count(),
        .under = playback_underruns(),
        .over  = capture_overruns(),
    };
    xQueueOverwrite(g_status_queue, &st);  /* host always reads the latest */
}

void control_task(void *arg)
{
    (void)arg;
    command_t cmd;
    bool debounce_pending = false;
    TickType_t debounce_until = 0;

    playback_set_volume(s_volume);
    radio_set_channel(s_channel);

    for (;;) {
        /* Commands, or time out every CONTROL_PERIOD_MS to check the button */
        if (xQueueReceive(g_cmd_queue, &cmd, pdMS_TO_TICKS(CONTROL_PERIOD_MS)) == pdTRUE) {
            apply_command(&cmd);
        }

        /* Edge from the ISR: restart the debounce window */
        if (ulTaskNotifyTake(pdTRUE, 0) > 0) {
            debounce_pending = true;
            debounce_until = xTaskGetTickCount() + pdMS_TO_TICKS(DEBOUNCE_MS);
        }
        if (debounce_pending && (int32_t)(xTaskGetTickCount() - debounce_until) >= 0) {
            debounce_pending = false;
            s_button_ptt = gpio_get_level(PIN_PTT) == 0;  /* pressed = pulled to GND */
        }

        update_state();
        publish_status();
    }
}
