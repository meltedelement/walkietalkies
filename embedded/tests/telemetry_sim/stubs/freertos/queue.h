#pragma once
#include "FreeRTOS.h"
typedef void *QueueHandle_t;
BaseType_t xQueueReceive(QueueHandle_t q, void *buf, TickType_t ticks);
BaseType_t sim_queue_overwrite(QueueHandle_t q, const void *item);
#define xQueueOverwrite(q, item) sim_queue_overwrite((q), (item))
BaseType_t xQueuePeek(QueueHandle_t q, void *buf, TickType_t ticks);
