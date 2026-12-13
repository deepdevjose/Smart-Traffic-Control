#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

enum { TRAFFIC_HISTORY_LIMIT = 8, TRAFFIC_SAVE_INTERVAL_S = 15 };

typedef struct {
    uint64_t time_ms;
    uint32_t session;
    uint32_t on_red;
} traffic_history_entry_t;

typedef struct {
    uint32_t version;
    uint32_t session;
    uint32_t vehicle_total;
    uint32_t red_total;
    traffic_history_entry_t vehicles[TRAFFIC_HISTORY_LIMIT];
    traffic_history_entry_t crossings[TRAFFIC_HISTORY_LIMIT];
} traffic_history_data_t;

typedef struct {
    traffic_history_data_t data;
    uint32_t saved_vehicles;
    uint32_t saved_crossings;
    esp_err_t flash_error;
} traffic_history_snapshot_t;

esp_err_t traffic_history_init(void);
void traffic_history_record(uint64_t time_ms, bool on_red);
traffic_history_snapshot_t traffic_history_snapshot(void);
