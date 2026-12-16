/**
 * ctrl_link.c - Radio role. The control task's view of the link to the other
 * board: is it up, and a non-blocking way to send a control message.
 * The BLE code behind it (connect/disconnect, GATT writes) is the radio task's job.
 */
#include <string.h>
#include "common.h"
#include "radio.h"

static volatile bool s_link_up;

bool radio_link_up(void)        { return s_link_up; }
void radio_set_link(bool up)    { s_link_up = up; }

static bool send_frame(const ctrl_frame_t *f)
{
    return xQueueSend(g_ctrl_tx_queue, f, 0) == pdTRUE;  /* full: dropped, never wait */
}

bool radio_send_ctrl(const ctrl_msg_t *m)
{
    ctrl_frame_t f = {0};
    f.msg = *m;
    return send_frame(&f);
}

bool radio_send_status(const status_msg_t *m)
{
    ctrl_frame_t f = {0};
    f.status = *m;
    return send_frame(&f);
}

/* Receive side. Same rule as the ESP-NOW callback: copy into a queue and
 * return; the control task does the work. Anything with a wrong length for its
 * type is dropped here, so the control task only ever sees well-formed frames. */
bool radio_on_ctrl_frame(const uint8_t *data, uint16_t len)
{
    if (len == 0 || len > CTRL_FRAME_MAX || ctrl_frame_len(data[0]) != len) return false;
    ctrl_frame_t f = {0};
    memcpy(f.raw, data, len);
    return xQueueSend(g_ctrl_rx_queue, &f, 0) == pdTRUE;
}
