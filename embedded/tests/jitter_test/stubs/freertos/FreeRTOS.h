/* Just enough FreeRTOS for jitter_buffer.c to build on a laptop. */
#pragma once
#include <stdint.h>
typedef int          BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t     TickType_t;
#define pdTRUE  1
#define pdFALSE 0
