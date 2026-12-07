#pragma once

#include <cstdint>

#include "protocol.hpp"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace diagnostic {

#ifdef CONFIG_DIAG_LEDS_VERIFIED
constexpr bool leds_verified = true;
#else
constexpr bool leds_verified = false;
#endif
#ifdef CONFIG_DIAG_BUTTON_EMERGENCY_VERIFIED
constexpr bool button_emergency_verified = true;
#else
constexpr bool button_emergency_verified = false;
#endif
#ifdef CONFIG_DIAG_BUTTON_NS_VERIFIED
constexpr bool button_ns_verified = true;
#else
constexpr bool button_ns_verified = false;
#endif
#ifdef CONFIG_DIAG_BUTTON_EW_VERIFIED
constexpr bool button_ew_verified = true;
#else
constexpr bool button_ew_verified = false;
#endif
#ifdef CONFIG_DIAG_ULTRASONIC_VERIFIED
constexpr bool ultrasonic_verified = true;
#else
constexpr bool ultrasonic_verified = false;
#endif
#ifdef CONFIG_DIAG_BUZZER_VERIFIED
constexpr bool buzzer_verified = true;
#else
constexpr bool buzzer_verified = false;
#endif

enum class Status : std::uint8_t { not_tested, fail };

struct Message {
    Device device;
    Status status;
    bool update_status;
    bool attempted;
    std::uint32_t generation;
    char text[160];
};

struct Context {
    QueueHandle_t uart_events;
    QueueHandle_t messages;
    QueueHandle_t leds;
    QueueHandle_t buttons;
    QueueHandle_t ultrasonic;
    QueueHandle_t buzzer;
    bool leds_ready;
    bool buttons_ready;
    bool ultrasonic_ready;
    bool buzzer_ready;
};

void report(Context& context, Device device, Status status, bool update_status,
            bool attempted, const char* format, ...)
    __attribute__((format(printf, 6, 7)));
void report_test(Context& context, Device device, Status status, bool update_status,
                 bool attempted, std::uint32_t generation, const char* format, ...)
    __attribute__((format(printf, 7, 8)));
void led_task(void* argument);
void button_task(void* argument);
void ultrasonic_task(void* argument);
void buzzer_task(void* argument);

}  // namespace diagnostic
