#include "diagnostics.h"

esp_err_t buzzer_init(void)
{
    gpio_set_level(PIN_BUZZER, 0);
    const gpio_config_t config = {
        .pin_bit_mask = BIT64(PIN_BUZZER),
        .mode = GPIO_MODE_OUTPUT,
    };
    return gpio_config(&config);
}

bool buzzer_test_step(int64_t elapsed_us)
{
    static bool previous;
    const bool on = elapsed_us >= 0 && elapsed_us < 300000;
    if (on != previous) {
        gpio_set_level(PIN_BUZZER, on);
        previous = on;
    }
    return on;
}
