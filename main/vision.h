#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "plate.h"

typedef struct {
    esp_err_t error;
    uint32_t processed;
    uint32_t skipped;
    uint32_t decode_errors;
    uint32_t jpeg_copy_us;
    uint32_t decode_us;
    uint32_t roi_preprocess_us;
    uint32_t plate_us;
    uint64_t jpeg_copy_total_us;
    uint64_t decode_total_us;
    uint64_t roi_preprocess_total_us;
    uint32_t pipeline_max_us;
    uint64_t pipeline_total_us;
    uint16_t decoded_width, decoded_height;
    uint8_t mean_luma;
} vision_metrics_t;

typedef struct {
    plate_reading_t reading;
    uint64_t time_ms;
} vision_plate_t;

enum { VISION_INPUT_SIDE = 96 };

esp_err_t vision_start(void);
void vision_frame_available(void);
bool vision_set_enabled(bool enabled);
bool vision_is_enabled(void);
vision_metrics_t vision_metrics(void);
vision_plate_t vision_plate(void);
