extern "C" {
#include "esp_log.h"
}

namespace {

constexpr char kLogTag[] = "smart-traffic";

}  // namespace

extern "C" void app_main(void)
{
    ESP_LOGI(kLogTag, "Smart Traffic Control firmware foundation started");
    ESP_LOGI(kLogTag, "ESP-IDF v6.1.1 / ESP32-S3 target");
}
