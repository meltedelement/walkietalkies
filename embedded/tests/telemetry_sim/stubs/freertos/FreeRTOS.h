/* Minimal FreeRTOS stand-in so control_task.c builds and runs on a laptop. */
#pragma once
#include <stdint.h>
typedef uint32_t TickType_t;
typedef int      BaseType_t;
#define pdTRUE  1
#define pdFALSE 0
#define configTICK_RATE_HZ 1000
#define pdMS_TO_TICKS(ms) ((TickType_t)(((uint64_t)(ms) * configTICK_RATE_HZ) / 1000))
#define configASSERT(x) do { } while (0)
#define portTICK_PERIOD_MS (1000 / configTICK_RATE_HZ)
