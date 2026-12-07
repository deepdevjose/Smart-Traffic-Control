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
    Device active_device = Device::red;
    std::int64_t deadline = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.leds, &cmd, 0) == pdTRUE) {
            if (cmd.stop) {
                if (initialized) {
                    const esp_err_t err = set_all_off(active_high);
                    const Device stopped = active ? active_device : cmd.device;
                    active = false;
                    if (err != ESP_OK) report(ctx, stopped, Status::fail, true, false,
                                               "FAIL: LED shutdown: %s", esp_err_to_name(err));
                    else report(ctx, stopped, Status::not_tested, true, false, "LED test stopped");
                }
            } else {
                if (!leds_verified) {
                report(ctx, cmd.device, Status::not_tested, false, false,
                       "NOT TESTED: LED electrical configuration not verified");
                } else {
                const bool requested_high = cmd.arg1 != 0;
                esp_err_t err = ESP_OK;
                if (initialized && requested_high != active_high) {
                    report(ctx, cmd.device, Status::fail, true, false,
                           "FAIL: LED polarity cannot change without reboot");
                } else {
                    if (!initialized) {
                        active_high = requested_high;
                        err = set_all_off(active_high);
                        if (err == ESP_OK) {
                            err = configure_outputs(pin_mask(traffic_red) | pin_mask(traffic_yellow) |
                                                    pin_mask(traffic_green));
                        }
                        if (active) {
                            report(ctx, active_device, Status::not_tested, true, false, "LED test interrupted");
                        }
                        initialized = err == ESP_OK;
                    }
                    if (err == ESP_OK) err = set_all_off(active_high);
                    active = false;
                    if (err == ESP_OK) {
                        const auto index = static_cast<std::size_t>(cmd.device);
                        err = gpio_set_level(kLeds[index], active_high ? 1 : 0);
                    }
                    if (err != ESP_OK) {
                        report(ctx, cmd.device, Status::fail, true, false, "FAIL: LED GPIO: %s", esp_err_to_name(err));
                    } else {
                        active = true;
                        active_device = cmd.device;
                        deadline = esp_timer_get_time() + static_cast<std::int64_t>(cmd.arg2) * 1000;
                        report(ctx, cmd.device, Status::not_tested, true, false,
                               "LED energized for %u ms; observe it",
                               static_cast<unsigned>(cmd.arg2));
                    }
                }
                }
            }
        }
        if (active && esp_timer_get_time() >= deadline) {
            const esp_err_t err = set_all_off(active_high);
            active = false;
            if (err != ESP_OK) report(ctx, active_device, Status::fail, true, false,
                                       "FAIL: LED shutdown: %s", esp_err_to_name(err));
            else report(ctx, active_device, Status::not_tested, false, true,
                        "LED test complete; confirm observed result");
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

void buzzer_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    bool initialized = false;
    bool active = false;
    std::int64_t deadline = 0;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.buzzer, &cmd, 0) == pdTRUE) {
            if (cmd.stop) {
                if (initialized) {
                    const esp_err_t err = gpio_set_level(buzzer, 0);
                    active = false;
                    if (err != ESP_OK) report(ctx, Device::buzzer, Status::fail, true, false,
                                               "FAIL: buzzer shutdown: %s", esp_err_to_name(err));
                    else report(ctx, Device::buzzer, Status::not_tested, true, false, "Buzzer test stopped");
                }
            } else {
                if (!buzzer_verified) {
                report(ctx, Device::buzzer, Status::not_tested, false, false,
                       "NOT TESTED: buzzer electrical configuration not verified");
                } else {
                esp_err_t err = ESP_OK;
                if (!initialized) {
                    err = gpio_set_level(buzzer, 0);
                    if (err == ESP_OK) err = configure_outputs(pin_mask(buzzer));
                    initialized = err == ESP_OK;
                }
                if (err == ESP_OK) err = gpio_set_level(buzzer, 1);
                if (err != ESP_OK) {
                    report(ctx, Device::buzzer, Status::fail, true, false, "FAIL: buzzer GPIO: %s", esp_err_to_name(err));
                } else {
                    active = true;
                    deadline = esp_timer_get_time() + static_cast<std::int64_t>(cmd.arg1) * 1000;
                    report(ctx, Device::buzzer, Status::not_tested, true, false,
                           "Buzzer energized for %u ms; observe it",
                           static_cast<unsigned>(cmd.arg1));
                }
                }
            }
        }
        if (active && esp_timer_get_time() >= deadline) {
            const esp_err_t err = gpio_set_level(buzzer, 0);
            active = false;
            if (err != ESP_OK) report(ctx, Device::buzzer, Status::fail, true, false,
                                       "FAIL: buzzer shutdown: %s", esp_err_to_name(err));
            else report(ctx, Device::buzzer, Status::not_tested, false, true,
                        "Buzzer test complete; confirm observed result");
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

}  // namespace diagnostic
