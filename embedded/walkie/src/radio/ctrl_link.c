/**
 * ctrl_link.c - Radio role. The control task's view of the link to the other
 * board: is it up, and a non-blocking way to send a control message.
 * The BLE code behind it (connect/disconnect, GATT writes) is the radio task's job.
 */
#include "common.h"
#include "radio.h"

static volatile bool s_link_up;

bool radio_link_up(void)        { return s_link_up; }
void radio_set_link(bool up)    { s_link_up = up; }

bool radio_send_ctrl(const ctrl_msg_t *m)
{
    return xQueueSend(g_ctrl_tx_queue, m, 0) == pdTRUE;  /* full: dropped, never wait */
}

/* Receive side. Same rule as the ESP-NOW callback: copy into a queue and
 * return; the control task does the work. */
bool radio_on_ctrl_msg(const ctrl_msg_t *m)
{
    return xQueueSend(g_ctrl_rx_queue, m, 0) == pdTRUE;
}
