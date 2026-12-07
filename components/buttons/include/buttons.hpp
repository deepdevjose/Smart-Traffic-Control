#pragma once

#include <cstdint>

#include "button_debouncer.hpp"
#include "driver/gpio.h"
#include "esp_err.h"

namespace smart_traffic::buttons {

enum class Button : std::uint8_t {
    emergency,
    north_south_demand,
    east_west_demand,
};

enum class ActiveLevel : std::uint8_t {
    low,
    high,
};

enum class Pull : std::uint8_t {
    floating,
    up,
    down,
};

struct Config {
    Button button;
    ActiveLevel active_level;
    Pull pull;
    std::uint32_t debounce_ms;
};

class Input {
public:
    explicit Input(const Config& config);
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    esp_err_t init();
    esp_err_t sample(Event& event);
    esp_err_t sample(bool& raw_high, Event& event);
    bool stable_known() const { return debouncer_.stable_known(); }
    bool stable_pressed() const { return debouncer_.stable_pressed(); }

private:
    const Config config_;
    Debouncer debouncer_;
    gpio_num_t pin_ = GPIO_NUM_NC;
    bool initialized_ = false;
};

}  // namespace smart_traffic::buttons
