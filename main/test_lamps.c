#include "diagnostics.h"

static const int active_level = 1;
static const gpio_num_t pins[] = { PIN_RED, PIN_YELLOW, PIN_GREEN };

esp_err_t lamps_init(void)
{
    for (unsigned i = 0; i < 3; i++) {
        gpio_set_level(pins[i], !active_level);
    }
    const gpio_config_t config = {
        .pin_bit_mask = BIT64(PIN_RED) | BIT64(PIN_YELLOW) | BIT64(PIN_GREEN),
        .mode = GPIO_MODE_OUTPUT,
    };
    return gpio_config(&config);
}

void lamps_set(light_t current)
{
    static light_t previous = LIGHT_OFF;
    if (current != previous) {
        if (previous != LIGHT_OFF) {
            gpio_set_level(pins[previous - LIGHT_RED], !active_level);
        }
        if (current != LIGHT_OFF) {
            gpio_set_level(pins[current - LIGHT_RED], active_level);
        }
        previous = current;
    }
}

light_t lamps_test_step(int64_t elapsed_us)
{
    light_t current = LIGHT_OFF;
    if (elapsed_us >= 0 && elapsed_us < 3000000) {
        current = LIGHT_RED + elapsed_us / 1000000;
    }
    lamps_set(current);
    return current;
}
