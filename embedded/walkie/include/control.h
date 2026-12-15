/** control.h - Control role: PTT ISR, state machine, LED. */
#pragma once
#include <stdbool.h>

void control_task(void *arg);
void ptt_isr_init(void);  /* call after the control task exists */
void led_init(void);
void led_set(bool on);
