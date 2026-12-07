#include "diagnostic.hpp"

#include "driver/gpio.h"
#include "esp_timer.h"
#include "hardware_config.hpp"
#include "sdkconfig.h"
#include "freertos/task.h"

namespace diagnostic {
namespace {

using namespace smart_traffic::hardware::pins;
constexpr gpio_num_t kLeds[] = {traffic_red, traffic_yellow, traffic_green};

esp_err_t set_all_off(bool active_high)
{
    esp_err_t first_error = ESP_OK;
    for (const gpio_num_t pin : kLeds) {
        const esp_err_t error = gpio_set_level(pin, active_high ? 0 : 1);
        if (first_error == ESP_OK && error != ESP_OK) first_error = error;
    }
    return first_error;
}

esp_err_t configure_outputs(std::uint64_t mask)
{
    gpio_config_t config{};
    config.pin_bit_mask = mask;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    return gpio_config(&config);
}

std::uint64_t pin_mask(gpio_num_t pin)
{
    return std::uint64_t{1} << static_cast<unsigned>(pin);
}

}  // namespace

void led_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    bool initialized = false;
    bool active_high = false;
    bool active = false;
    bool shutdown_failed = false;
    Device active_device = Device::red;
    std::uint32_t active_generation = 0;
    std::int64_t deadline = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.leds, &cmd, 0) == pdTRUE) {
            if (cmd.stop) {
                if (initialized) {
                    const esp_err_t err = set_all_off(active_high);
                    const Device stopped = active ? active_device : cmd.device;
                    const std::uint32_t generation = stopped == cmd.device ? cmd.generation : active_generation;
                    if (err != ESP_OK) {
                        active = true;
                        active_device = stopped;
                        active_generation = generation;
                        deadline = esp_timer_get_time();
                        shutdown_failed = true;
                        report_test(ctx, stopped, Status::fail, true, false, generation,
                               "FAIL: LED shutdown: %s; retrying", esp_err_to_name(err));
                    } else {
                        active = false;
                        if (!shutdown_failed) {
                            report_test(ctx, stopped, Status::not_tested, true, false, generation, "LED test stopped");
                        } else {
                            report_test(ctx, stopped, Status::fail, true, false, generation, "LED shutdown recovered after error");
                            shutdown_failed = false;
                        }
                    }
                }
            } else if (!leds_verified) {
                report(ctx, cmd.device, Status::not_tested, false, false,
                       "NOT TESTED: LED electrical configuration not verified");
            } else if (shutdown_failed) {
                report_test(ctx, cmd.device, Status::fail, true, false, cmd.generation, "FAIL: LED shutdown pending");
            } else {
                const bool requested_high = cmd.arg1 != 0;
                esp_err_t err = ESP_OK;
                if (initialized && requested_high != active_high) {
                    report_test(ctx, cmd.device, Status::fail, true, false, cmd.generation,
                           "FAIL: LED polarity cannot change without reboot");
                } else {
                    if (!initialized) {
                        active_high = requested_high;
                        err = set_all_off(active_high);
                        if (err == ESP_OK) {
                            err = configure_outputs(pin_mask(traffic_red) | pin_mask(traffic_yellow) |
                                                    pin_mask(traffic_green));
                        }
                        initialized = err == ESP_OK;
                    }
                    if (err == ESP_OK) err = set_all_off(active_high);
                    if (err == ESP_OK) {
                        if (active) {
                            report_test(ctx, active_device, Status::not_tested, true, false,
                                        active_generation, "LED test interrupted");
                        }
                        active = false;
                        const auto index = static_cast<std::size_t>(cmd.device);
                        err = gpio_set_level(kLeds[index], active_high ? 1 : 0);
                    }
                    if (err != ESP_OK) {
                        if (!active) {
                            active_device = cmd.device;
                            active_generation = cmd.generation;
                        }
                        active = true;
                        shutdown_failed = true;
                        deadline = esp_timer_get_time();
                        report_test(ctx, active_device, Status::fail, true, false, active_generation,
                               "FAIL: LED GPIO: %s; retrying shutdown", esp_err_to_name(err));
                        if (active_device != cmd.device || active_generation != cmd.generation) {
                            report_test(ctx, cmd.device, Status::fail, true, false, cmd.generation,
                                        "FAIL: previous LED did not switch off");
                        }
                    } else {
                        active = true;
                        active_device = cmd.device;
                        active_generation = cmd.generation;
                        deadline = esp_timer_get_time() + static_cast<std::int64_t>(cmd.arg2) * 1000;
                        report_test(ctx, cmd.device, Status::not_tested, true, false, cmd.generation,
                               "LED energized for %u ms; observe it",
                               static_cast<unsigned>(cmd.arg2));
                    }
                }
            }
        }
        if (active && esp_timer_get_time() >= deadline) {
            const esp_err_t err = set_all_off(active_high);
            if (err != ESP_OK) {
                if (!shutdown_failed) {
                    report_test(ctx, active_device, Status::fail, true, false, active_generation,
                           "FAIL: LED shutdown: %s; retrying", esp_err_to_name(err));
                }
                shutdown_failed = true;
            } else {
                active = false;
                if (shutdown_failed) {
                    report_test(ctx, active_device, Status::fail, true, false, active_generation,
                                "LED shutdown recovered after error");
                    shutdown_failed = false;
                } else {
                    report_test(ctx, active_device, Status::not_tested, false, true, active_generation,
                           "LED test complete; confirm observed result");
                }
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

void buzzer_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    bool initialized = false;
    bool active = false;
    bool shutdown_failed = false;
    std::uint32_t active_generation = 0;
    std::int64_t deadline = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.buzzer, &cmd, 0) == pdTRUE) {
            if (cmd.stop) {
                if (initialized) {
                    active_generation = cmd.generation;
                    const esp_err_t err = gpio_set_level(buzzer, 0);
                    if (err != ESP_OK) {
                        active = true;
                        deadline = esp_timer_get_time();
                        shutdown_failed = true;
                        report_test(ctx, Device::buzzer, Status::fail, true, false, active_generation,
                               "FAIL: buzzer shutdown: %s; retrying", esp_err_to_name(err));
                    } else {
                        active = false;
                        if (!shutdown_failed) {
                            report_test(ctx, Device::buzzer, Status::not_tested, true, false, active_generation,
                                        "Buzzer test stopped");
                        } else {
                            report_test(ctx, Device::buzzer, Status::fail, true, false, active_generation,
                                        "Buzzer shutdown recovered after error");
                            shutdown_failed = false;
                        }
                    }
                }
            } else if (!buzzer_verified) {
                report(ctx, Device::buzzer, Status::not_tested, false, false,
                       "NOT TESTED: buzzer electrical configuration not verified");
            } else if (shutdown_failed) {
                report_test(ctx, Device::buzzer, Status::fail, true, false, cmd.generation,
                            "FAIL: buzzer shutdown pending");
            } else {
                esp_err_t err = ESP_OK;
                if (!initialized) {
                    err = gpio_set_level(buzzer, 0);
                    if (err == ESP_OK) err = configure_outputs(pin_mask(buzzer));
                    initialized = err == ESP_OK;
                }
                if (err == ESP_OK) err = gpio_set_level(buzzer, 1);
                active_generation = cmd.generation;
                if (err != ESP_OK) {
                    active = true;
                    shutdown_failed = true;
                    deadline = esp_timer_get_time();
                    report_test(ctx, Device::buzzer, Status::fail, true, false, active_generation,
                                "FAIL: buzzer GPIO: %s", esp_err_to_name(err));
                } else {
                    active = true;
                    deadline = esp_timer_get_time() + static_cast<std::int64_t>(cmd.arg1) * 1000;
                    report_test(ctx, Device::buzzer, Status::not_tested, true, false, active_generation,
                           "Buzzer energized for %u ms; observe it",
                           static_cast<unsigned>(cmd.arg1));
                }
            }
        }
        if (active && esp_timer_get_time() >= deadline) {
            const esp_err_t err = gpio_set_level(buzzer, 0);
            if (err != ESP_OK) {
                if (!shutdown_failed) {
                    report_test(ctx, Device::buzzer, Status::fail, true, false, active_generation,
                           "FAIL: buzzer shutdown: %s; retrying", esp_err_to_name(err));
                }
                shutdown_failed = true;
            } else {
                active = false;
                if (shutdown_failed) {
                    report_test(ctx, Device::buzzer, Status::fail, true, false, active_generation,
                                "Buzzer shutdown recovered after error");
                    shutdown_failed = false;
                } else {
                    report_test(ctx, Device::buzzer, Status::not_tested, false, true, active_generation,
                           "Buzzer test complete; confirm observed result");
                }
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

}  // namespace diagnostic
