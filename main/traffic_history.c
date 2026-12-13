#include "traffic_history.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

enum { HISTORY_VERSION = 1 };
static const char *const history_key = "counts_v1";
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static nvs_handle_t history_nvs;
static traffic_history_snapshot_t history = {
    .data = {.version = HISTORY_VERSION, .session = 1},
    .flash_error = ESP_ERR_INVALID_STATE,
};

traffic_history_snapshot_t traffic_history_snapshot(void)
{
    portENTER_CRITICAL(&lock);
    const traffic_history_snapshot_t snapshot = history;
    portEXIT_CRITICAL(&lock);
    return snapshot;
}

void traffic_history_record(uint64_t time_ms, bool on_red)
{
    portENTER_CRITICAL(&lock);
    traffic_history_data_t *data = &history.data;
    const traffic_history_entry_t entry = {
        .time_ms = time_ms, .session = data->session, .on_red = on_red,
    };
    data->vehicles[data->vehicle_total++ % TRAFFIC_HISTORY_LIMIT] = entry;
    if (on_red) {
        data->crossings[data->red_total++ % TRAFFIC_HISTORY_LIMIT] = entry;
    }
    portEXIT_CRITICAL(&lock);
}

static void flash_task(void *context)
{
    (void)context;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TRAFFIC_SAVE_INTERVAL_S * 1000));
        const traffic_history_snapshot_t snapshot = traffic_history_snapshot();
        if (snapshot.data.vehicle_total == snapshot.saved_vehicles) continue;

        esp_err_t err = nvs_set_blob(history_nvs, history_key, &snapshot.data, sizeof(snapshot.data));
        if (err == ESP_OK) err = nvs_commit(history_nvs);

        portENTER_CRITICAL(&lock);
        history.flash_error = err;
        if (err == ESP_OK) {
            history.saved_vehicles = snapshot.data.vehicle_total;
            history.saved_crossings = snapshot.data.red_total;
        }
        portEXIT_CRITICAL(&lock);
    }
}

esp_err_t traffic_history_init(void)
{
    // Initialization finishes before the sensor and HTTP tasks start.
    esp_err_t err = nvs_open("traffic_log", NVS_READWRITE, &history_nvs);
    if (err == ESP_OK) {
        traffic_history_data_t previous;
        size_t size = sizeof(previous);
        err = nvs_get_blob(history_nvs, history_key, &previous, &size);
        if (err == ESP_OK) {
            if (size != sizeof(previous) || previous.version != HISTORY_VERSION ||
                previous.red_total > previous.vehicle_total) {
                err = ESP_ERR_INVALID_VERSION;
            } else {
                history.data = previous;
                history.data.session++;
                history.saved_vehicles = previous.vehicle_total;
                history.saved_crossings = previous.red_total;
            }
        } else if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
        if (err == ESP_OK &&
            xTaskCreate(flash_task, "traffic_flash", 3072, NULL, 2, NULL) != pdPASS) {
            err = ESP_ERR_NO_MEM;
        }
        if (err != ESP_OK) nvs_close(history_nvs);
    }
    history.flash_error = err;
    return err;
}
