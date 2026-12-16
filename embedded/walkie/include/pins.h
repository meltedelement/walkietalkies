/**
 * pins.h - FireBeetle ESP32 wiring. Check every pin against the board's
 * pinout before soldering; mark it confirmed here once checked.
 */
#pragma once

#include "driver/gpio.h"

#define PIN_MIC              GPIO_NUM_36  /* A0, ADC1_CH0. ADC1: ADC2 cannot be read while Wi-Fi runs */
#define PIN_DAC              GPIO_NUM_25  /* DAC1 -> amp -> speaker                                    */
#define PIN_PTT              GPIO_NUM_27  /* button to GND, internal pull-up. NOT GPIO34-39 (no pull-ups) */
#define PIN_LED              GPIO_NUM_2   /* on-board LED                                            */
#define PIN_TIMING_CAPTURE   GPIO_NUM_16  /* high while a capture block is processed (for a scope)    */
#define PIN_TIMING_PLAYBACK  GPIO_NUM_17  /* high while a playback block is processed (for a scope)   */
