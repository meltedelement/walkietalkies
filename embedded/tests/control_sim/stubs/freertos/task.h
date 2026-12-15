#pragma once
#include "FreeRTOS.h"
typedef void *TaskHandle_t;
TickType_t xTaskGetTickCount(void);
uint32_t   ulTaskNotifyTake(BaseType_t clear, TickType_t ticks);
