#include "vision.h"
#include "diagnostics.h"
#include <stdatomic.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "jpeg_decoder.h"

enum { DECODE_CAPACITY = 64 * 1024, SCRATCH_SIZE = 8 * 1024 };

static portMUX_TYPE metrics_lock = portMUX_INITIALIZER_UNLOCKED;
static vision_metrics_t metrics = { .error = ESP_ERR_INVALID_STATE };
static TaskHandle_t task;
static atomic_bool enabled = true;
static uint8_t *jpeg;
static uint8_t *rgb;
static uint8_t *input;
static void *scratch;

static void publish(const vision_metrics_t *result)
{
    portENTER_CRITICAL(&metrics_lock);
    metrics = *result;
    portEXIT_CRITICAL(&metrics_lock);
}

vision_metrics_t vision_metrics(void)
{
    portENTER_CRITICAL(&metrics_lock);
    vision_metrics_t result = metrics;
    portEXIT_CRITICAL(&metrics_lock);
    return result;
}

bool vision_set_enabled(bool value)
{
    if (!task) {
        return false;
    }
    atomic_store(&enabled, value);
    return true;
}

bool vision_is_enabled(void)
{
    return task && atomic_load(&enabled);
}

void vision_frame_available(void)
{
    if (vision_is_enabled()) {
        // A single pending bit coalesces arrivals while the consumer is busy.
        xTaskNotify(task, 1, eSetBits);
    }
}

static uint8_t prepare_roi(const uint8_t *rgb, unsigned width, unsigned height, uint8_t *input)
{
    // Exclude an eighth of each side and the top third.
    const unsigned left = width / 8, top = height / 3;
    const unsigned crop_width = width - 2 * left, crop_height = height - top;
    for (unsigned y = 0; y < VISION_INPUT_SIDE; y++) {
        const unsigned source_y = top + y * crop_height / VISION_INPUT_SIDE;
        for (unsigned x = 0; x < VISION_INPUT_SIDE; x++) {
            const unsigned source_x = left + x * crop_width / VISION_INPUT_SIDE;
            const uint8_t *pixel = &rgb[3 * (source_y * width + source_x)];
            input[y * VISION_INPUT_SIDE + x] = (77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]) >> 8;
        }
    }

    unsigned luma = 0;
    for (unsigned i = 0; i < VISION_INPUT_SIDE * VISION_INPUT_SIDE; i++) {
        luma += input[i];
    }
    return luma / (VISION_INPUT_SIDE * VISION_INPUT_SIDE);
}

static void vision_task(void *context)
{
    vision_metrics_t result = { .error = ESP_OK };
    publish(&result);
    uint32_t last_sequence = 0;
    for (;;) {
        // Periodic wake also acquires a frame when enabling after a pause.
        xTaskNotifyWait(0, UINT32_MAX, NULL, pdMS_TO_TICKS(200));
        if (!atomic_load(&enabled)) {
            last_sequence = 0;
            continue;
        }

        const uint32_t previous = last_sequence;
        const int64_t started = esp_timer_get_time();
        const size_t size = camera_copy_jpeg(jpeg, &last_sequence);
        if (!size) {
            continue;
        }
        if (previous) {
            result.skipped += last_sequence - previous - 1;
        }
        esp_jpeg_image_cfg_t cfg = {
            .indata = jpeg,
            .indata_size = size,
            .outbuf = rgb,
            .outbuf_size = DECODE_CAPACITY,
            .out_format = JPEG_IMAGE_FORMAT_RGB888,
            .out_scale = JPEG_IMAGE_SCALE_1_4,
            .advanced = { .working_buffer = scratch, .working_buffer_size = SCRATCH_SIZE },
        };
        esp_jpeg_image_output_t decoded;
        const int64_t decode_start = esp_timer_get_time();
        result.error = esp_jpeg_decode(&cfg, &decoded);
        const int64_t decoded_at = esp_timer_get_time();
        if (result.error == ESP_OK && decoded.width && decoded.height) {
            result.mean_luma = prepare_roi(rgb, decoded.width, decoded.height, input);
            const int64_t end = esp_timer_get_time();
            result.decoded_width = decoded.width;
            result.decoded_height = decoded.height;
            result.decode_us = decoded_at - decode_start;
            result.preprocess_us = end - decoded_at;
            const uint32_t elapsed = end - started;
            result.pipeline_total_us += elapsed;
            if (elapsed > result.pipeline_max_us) {
                result.pipeline_max_us = elapsed;
            }
            result.processed++;
        } else {
            result.decode_errors++;
        }
        publish(&result);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

esp_err_t vision_start(void)
{
    const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    jpeg = heap_caps_malloc(CAMERA_JPEG_CAPACITY, psram);
    rgb = heap_caps_malloc(DECODE_CAPACITY, psram);
    input = heap_caps_malloc(VISION_INPUT_SIDE * VISION_INPUT_SIDE, psram);
    scratch = heap_caps_malloc(SCRATCH_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (jpeg && rgb && input && scratch &&
        xTaskCreate(vision_task, "vision_task", 4096, NULL, 2, &task) == pdPASS) {
        return ESP_OK;
    }
    free(jpeg);
    free(rgb);
    free(input);
    free(scratch);
    const vision_metrics_t failure = { .error = ESP_ERR_NO_MEM };
    publish(&failure);
    return ESP_ERR_NO_MEM;
}
