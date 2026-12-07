#include "buttons.hpp"

#include "esp_timer.h"
#include "hardware_config.hpp"

namespace smart_traffic::buttons {
namespace {

gpio_num_t button_pin(Button button)
{
    using namespace hardware::pins;
    switch (button) {
    case Button::emergency:
        return emergency_button;
    case Button::north_south_demand:
        return north_south_button;
    case Button::east_west_demand:
        return east_west_button;
    }
    return GPIO_NUM_NC;
}

}  // namespace

Input::Input(const Config& config) : config_(config), debouncer_(config.debounce_ms) {}

esp_err_t Input::init()
{
    if (initialized_) {
        return ESP_ERR_INVALID_STATE;
    }
    const gpio_num_t pin = button_pin(config_.button);
    if (pin == GPIO_NUM_NC || config_.debounce_ms == 0 ||
        (config_.active_level != ActiveLevel::low && config_.active_level != ActiveLevel::high) ||
        (config_.pull != Pull::floating && config_.pull != Pull::up && config_.pull != Pull::down)) {
        return ESP_ERR_INVALID_ARG;
    }

    gpio_config_t gpio_config_data = {};
    gpio_config_data.pin_bit_mask = std::uint64_t{1} << static_cast<unsigned>(pin);
    gpio_config_data.mode = GPIO_MODE_INPUT;
    gpio_config_data.pull_up_en = config_.pull == Pull::up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    gpio_config_data.pull_down_en = config_.pull == Pull::down ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    gpio_config_data.intr_type = GPIO_INTR_DISABLE;
    const esp_err_t result = gpio_config(&gpio_config_data);
    if (result != ESP_OK) {
        return result;
    }
    pin_ = pin;
    initialized_ = true;
    return ESP_OK;
}

esp_err_t Input::sample(Event& event)
{
    bool raw_high = false;
    return sample(raw_high, event);
}

esp_err_t Input::sample(bool& raw_high, Event& event)
{
    event = Event::none;
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }
    const std::int64_t now_us = esp_timer_get_time();
    if (now_us < 0) {
        return ESP_ERR_INVALID_STATE;
    }
    raw_high = gpio_get_level(pin_) != 0;
    const bool pressed = config_.active_level == ActiveLevel::high ? raw_high : !raw_high;
    return debouncer_.sample(pressed, static_cast<std::uint64_t>(now_us) / 1000, event)
               ? ESP_OK
               : ESP_ERR_INVALID_STATE;
}

}  // namespace smart_traffic::buttons
