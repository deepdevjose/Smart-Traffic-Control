#include "diagnostics.h"

// Typical three-button modules pull the input to ground when pressed.
static const int active_level = 0;
static const gpio_num_t pins[] = { PIN_EMERGENCY, PIN_NS, PIN_EW };
static struct {
    bool initialized;
    bool raw;
    int64_t changed_us;
} inputs[BUTTON_COUNT];

esp_err_t buttons_init(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = BIT64(PIN_EMERGENCY) | BIT64(PIN_NS) | BIT64(PIN_EW),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = active_level == 0,
        .pull_down_en = active_level == 1,
    };
    return gpio_config(&config);
}

void buttons_sample(int64_t now, button_result_t results[BUTTON_COUNT])
{
    for (unsigned i = 0; i < BUTTON_COUNT; i++) {
        const bool raw = gpio_get_level(pins[i]) == active_level;
        if (!inputs[i].initialized) {
            inputs[i].initialized = true;
            inputs[i].raw = raw;
            results[i].pressed = raw;
        }
        if (raw != inputs[i].raw) {
            inputs[i].raw = raw;
            inputs[i].changed_us = now;
        }
        if (results[i].pressed != raw && now - inputs[i].changed_us >= 30000) {
            results[i].pressed = raw;
            if (raw) {
                results[i].presses++;
            }
        }
    }
}
