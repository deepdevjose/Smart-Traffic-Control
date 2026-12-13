#include "vision.h"
#include "plate_card.h"
#include "diagnostics.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "jpeg_decoder.h"

enum { DECODE_CAPACITY = 128 * 1024, SCRATCH_SIZE = 8 * 1024 };

static const char *const TAG = "vision";
static portMUX_TYPE metrics_lock = portMUX_INITIALIZER_UNLOCKED;
static vision_metrics_t metrics = { .error = ESP_ERR_INVALID_STATE };
static portMUX_TYPE plate_lock = portMUX_INITIALIZER_UNLOCKED;
static vision_plate_t latest_plate;
static TaskHandle_t task;
static atomic_bool enabled = true;
static uint8_t *jpeg;
static uint8_t *rgb;
static uint8_t *input;
static void *scratch;
static plate_card_workspace_t *card_workspace;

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

vision_plate_t vision_plate(void)
{
    portENTER_CRITICAL(&plate_lock);
    const vision_plate_t snapshot = latest_plate;
    portEXIT_CRITICAL(&plate_lock);
    return snapshot;
}

bool vision_set_enabled(bool value)
{
    if (!task) {
        return false;
    }
    atomic_store(&enabled, value);
    xTaskNotify(task, 1, eSetBits);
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
    const unsigned longest = crop_width > crop_height ? crop_width : crop_height;
    unsigned scaled_width = crop_width * VISION_INPUT_SIDE / longest;
    unsigned scaled_height = crop_height * VISION_INPUT_SIDE / longest;
    if (!scaled_width) {
        scaled_width = 1;
    }
    if (!scaled_height) {
        scaled_height = 1;
    }
    const unsigned x_offset = (VISION_INPUT_SIDE - scaled_width) / 2;
    const unsigned y_offset = (VISION_INPUT_SIDE - scaled_height) / 2;
    memset(input, 0, VISION_INPUT_SIDE * VISION_INPUT_SIDE);
    unsigned luma = 0;
    for (unsigned y = 0; y < scaled_height; y++) {
        const unsigned source_y = top + y * crop_height / scaled_height;
        for (unsigned x = 0; x < scaled_width; x++) {
            const unsigned source_x = left + x * crop_width / scaled_width;
            const uint8_t *pixel = &rgb[3 * (source_y * width + source_x)];
            const uint8_t value = (77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]) >> 8;
            input[(y + y_offset) * VISION_INPUT_SIDE + x + x_offset] = value;
            luma += value;
        }
    }
    return luma / (scaled_width * scaled_height);
}

static unsigned recognized_characters(const plate_reading_t *plate)
{
    unsigned count = 0;
    for (const char *glyph = plate->visible_text; *glyph; glyph++) {
        count += *glyph != '?';
    }
    return count;
}

static void vision_task(void *context)
{
    vision_metrics_t result = { .error = ESP_OK };
    publish(&result);
    uint32_t last_sequence = 0;
    vision_plate_t observation = {0};
    uint64_t last_detail_scan = 0;
    uint64_t last_live_text_ms = 0;
    bool needs_detail = true;
    for (;;) {
        xTaskNotifyWait(0, UINT32_MAX, NULL, portMAX_DELAY);
        if (!atomic_load(&enabled)) {
            last_sequence = 0;
            continue;
        }

        const uint32_t previous = last_sequence;
        const int64_t started = esp_timer_get_time();
        uint64_t frame_ms;
        const size_t size = camera_copy_jpeg(jpeg, &last_sequence, &frame_ms);
        const int64_t copied_at = esp_timer_get_time();
        if (!size) {
            continue;
        }
        if (previous) {
            result.skipped += last_sequence - previous - 1;
        }
        const camera_result_t camera = camera_result();
        const bool detail = needs_detail && camera.width && camera.height &&
            (size_t)((camera.width + 1) / 2) * ((camera.height + 1) / 2) <= CARD_IMAGE_CAPACITY &&
            frame_ms - last_detail_scan >= 700;
        if (detail) last_detail_scan = frame_ms;
        esp_jpeg_image_cfg_t cfg = {
            .indata = jpeg,
            .indata_size = size,
            .outbuf = rgb,
            .outbuf_size = DECODE_CAPACITY,
            .out_format = JPEG_IMAGE_FORMAT_RGB888,
            .out_scale = detail ? JPEG_IMAGE_SCALE_1_2 : JPEG_IMAGE_SCALE_1_4,
            .advanced = { .working_buffer = scratch, .working_buffer_size = SCRATCH_SIZE },
        };
        esp_jpeg_image_output_t decoded;
        const int64_t decode_start = esp_timer_get_time();
        result.error = esp_jpeg_decode(&cfg, &decoded);
        const int64_t decoded_at = esp_timer_get_time();
        if (result.error == ESP_OK && decoded.width && decoded.height) {
            result.mean_luma = prepare_roi(rgb, decoded.width, decoded.height, input);
            const int64_t roi_done = esp_timer_get_time();
            result.decoded_width = decoded.width;
            result.decoded_height = decoded.height;
            result.decode_us = decoded_at - decode_start;
            result.jpeg_copy_us = copied_at - started;
            result.roi_preprocess_us = roi_done - decoded_at;
            result.jpeg_copy_total_us += result.jpeg_copy_us;
            result.decode_total_us += result.decode_us;
            result.roi_preprocess_total_us += result.roi_preprocess_us;
            plate_reading_t plate = {0};
            const bool found = plate_read(rgb, decoded.width, decoded.height, &plate) ||
                (card_workspace && plate_card_read(rgb, decoded.width, decoded.height, card_workspace, &plate));
            if (!detail) needs_detail = !found || !plate.text[0];
            if (found) {
                const plate_reading_t previous_read = observation.reading;
                if (frame_ms - last_live_text_ms < 1100 &&
                    abs((int)previous_read.x_percent - (int)plate.x_percent) <= 12 &&
                    abs((int)previous_read.y_percent - (int)plate.y_percent) <= 20 &&
                    recognized_characters(&previous_read) > recognized_characters(&plate)) {
                    strcpy(plate.visible_text, previous_read.visible_text);
                    strcpy(plate.text, previous_read.text);
                } else {
                    last_live_text_ms = frame_ms;
                }
                observation = (vision_plate_t){.reading = plate, .time_ms = frame_ms};
                portENTER_CRITICAL(&plate_lock);
                latest_plate = observation;
                portEXIT_CRITICAL(&plate_lock);
            }
            const int64_t end = esp_timer_get_time();
            result.plate_us = end - roi_done;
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
    }
}

esp_err_t vision_start(void)
{
    const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    jpeg = heap_caps_malloc(CAMERA_JPEG_CAPACITY, psram);
    rgb = heap_caps_malloc(DECODE_CAPACITY, psram);
    input = heap_caps_malloc(VISION_INPUT_SIDE * VISION_INPUT_SIDE, psram);
    scratch = heap_caps_malloc(SCRATCH_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    card_workspace = heap_caps_malloc(sizeof(*card_workspace), psram);
    if (!card_workspace) {
        ESP_LOGW(TAG, "Plate card recognition unavailable: could not allocate PSRAM workspace");
    }
    if (jpeg && rgb && input && scratch &&
        xTaskCreate(vision_task, "vision_task", 4096, NULL, 2, &task) == pdPASS) {
        return ESP_OK;
    }
    free(jpeg);
    free(rgb);
    free(input);
    free(scratch);
    free(card_workspace);
    const vision_metrics_t failure = { .error = ESP_ERR_NO_MEM };
    publish(&failure);
    return ESP_ERR_NO_MEM;
}
