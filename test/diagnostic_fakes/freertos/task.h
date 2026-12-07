#pragma once

#include "freertos/FreeRTOS.h"

TickType_t xTaskGetTickCount();
void vTaskDelayUntil(TickType_t* previous, TickType_t increment);
using TaskHandle_t = void*;
enum eNotifyAction { eSetBits };
TaskHandle_t xTaskGetCurrentTaskHandle();
int xTaskNotifyFromISR(TaskHandle_t task, std::uint32_t value, eNotifyAction action, BaseType_t* woken);
int xTaskNotifyWait(std::uint32_t clear_on_entry, std::uint32_t clear_on_exit,
                    std::uint32_t* notification, TickType_t timeout);
