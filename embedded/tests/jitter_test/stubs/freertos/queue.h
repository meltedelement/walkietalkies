#pragma once
#include "FreeRTOS.h"
typedef void *QueueHandle_t;
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q);
BaseType_t  xQueuePeek(QueueHandle_t q, void *item, TickType_t ticks);
BaseType_t  xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks);
