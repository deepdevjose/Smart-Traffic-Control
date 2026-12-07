#pragma once

#include "freertos/FreeRTOS.h"

using QueueHandle_t = void*;
int xQueueReceive(QueueHandle_t queue, void* item, TickType_t timeout);
QueueHandle_t xQueueCreate(unsigned length, unsigned item_size);
int xQueueSendFromISR(QueueHandle_t queue, const void* item, BaseType_t* woken);
