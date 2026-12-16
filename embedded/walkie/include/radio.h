/** radio.h - Radio role: ESP-NOW link. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ctrl_msg.h"

void radio_init(void);          /* Wi-Fi station + ESP-NOW + broadcast peer; call before tasks */
void radio_task(void *arg);
void radio_set_channel(uint8_t ch);
uint32_t radio_rx_count(void);
uint32_t radio_lost_count(void);       /* packets missing from the sequence (seq_track.h) */
uint32_t radio_resync_count(void);     /* sender restarts seen: jumps too big to be loss  */
uint32_t radio_late_count(void);       /* duplicates / out-of-order packets               */
uint32_t radio_send_fail_count(void);  /* esp_now_send() refused the packet               */
bool radio_rx_active(void);     /* a packet arrived in the last RX_ACTIVE_TIMEOUT_MS */

/* Link to the other board, for the control task (ctrl_link.c). Nothing here blocks. */
bool radio_link_up(void);                      /* is the board-to-board link connected      */
void radio_set_link(bool up);                  /* called by whatever owns the link          */
bool radio_send_ctrl(const ctrl_msg_t *m);     /* queue a control message for the other board;
                                                  false if the queue is full (dropped)      */
bool radio_send_status(const status_msg_t *m); /* queue B's counters for A (same rules)     */
bool radio_on_ctrl_frame(const uint8_t *data, uint16_t len);
                                               /* the link's receive callback calls this:
                                                  checks the length, copies into
                                                  g_ctrl_rx_queue and returns; false if
                                                  malformed or the queue is full            */

/* BLE control link (ble_link.c). Board B is built with -DBOARD_IS_B. */
void ble_link_init(void);        /* NimBLE up, start advertising (B) or scanning (A); after radio_init() */
void ble_link_task(void *arg);   /* sends everything queued on g_ctrl_tx_queue, one message at a time   */
