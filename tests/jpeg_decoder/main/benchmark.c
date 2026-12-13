#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_timer.h"
#include "jpeg_decoder.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern const uint8_t fixture_start[] asm("_binary_fixture_jpg_start");
extern const uint8_t fixture_end[] asm("_binary_fixture_jpg_end");

enum { ATTEMPTS = 24, SCRATCH_BYTES = 8192 };

static const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
static const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;

static int decode_frame(uint8_t *jpeg, size_t size, uint8_t *output, size_t capacity,
                        void *scratch, jpeg_dec_handle_t decoder, unsigned divisor)
{
    if (decoder) {
        jpeg_dec_io_t io = { .inbuf = jpeg, .inbuf_len = size, .outbuf = output };
        jpeg_dec_header_info_t info;
        int required = 0;
        jpeg_error_t err = jpeg_dec_parse_header(decoder, &io, &info);
        if (err == JPEG_ERR_OK) {
            err = jpeg_dec_get_outbuf_len(decoder, &required);
        }
        if (err != JPEG_ERR_OK || required <= 0 || (size_t)required != capacity) {
            return err != JPEG_ERR_OK ? err : ESP_ERR_INVALID_SIZE;
        }
        return jpeg_dec_process(decoder, &io);
    }

    esp_jpeg_image_cfg_t cfg = {
        .indata = jpeg,
        .indata_size = size,
        .outbuf = output,
        .outbuf_size = capacity,
        .out_format = JPEG_IMAGE_FORMAT_RGB888,
        .out_scale = divisor == 4 ? JPEG_IMAGE_SCALE_1_4 : JPEG_IMAGE_SCALE_1_8,
        .advanced = { .working_buffer = scratch, .working_buffer_size = SCRATCH_BYTES },
    };
    esp_jpeg_image_output_t info;
    const esp_err_t err = esp_jpeg_decode(&cfg, &info);
    if (err == ESP_OK && (info.width != 480 / divisor || info.height != 320 / divisor)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return err;
}

static void dump_rgb(const char *name, const uint8_t *output, size_t capacity)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t pos = 0; pos < capacity; pos += 96) {
        char line[193];
        size_t count = capacity - pos < 96 ? capacity - pos : 96;
        for (size_t i = 0; i < count; i++) {
            line[2 * i] = hex[output[pos + i] >> 4];
            line[2 * i + 1] = hex[output[pos + i] & 15];
        }
        line[2 * count] = '\0';
        printf("RGB %s %s\n", name, line);
        if ((pos / 96) % 16 == 15) {
            vTaskDelay(1);
        }
    }
}

static void run_case(const char *name, bool use_new, unsigned divisor, uint8_t *jpeg, size_t size)
{
    const unsigned width = 480 / divisor, height = 320 / divisor;
    const size_t capacity = width * height * 3;
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_start());
    uint8_t *output = heap_caps_aligned_alloc(16, capacity, psram);
    void *scratch = use_new ? NULL : heap_caps_malloc(SCRATCH_BYTES, internal);
    jpeg_dec_handle_t decoder = NULL;
    int setup = ESP_OK;
    if (!output || (!use_new && !scratch)) {
        setup = ESP_ERR_NO_MEM;
    } else if (use_new) {
        jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
        config.scale.width = width;
        config.scale.height = height;
        setup = jpeg_dec_open(&config, &decoder);
    }

    unsigned successes = 0;
    int last_error = setup;
    int64_t total_us = 0, successful_us = 0;
    if (setup == ESP_OK) {
        last_error = decode_frame(jpeg, size, output, capacity, scratch, decoder, divisor);
        for (unsigned i = 0; i < ATTEMPTS; i++) {
            const int64_t start = esp_timer_get_time();
            last_error = decode_frame(jpeg, size, output, capacity, scratch, decoder, divisor);
            const int64_t elapsed = esp_timer_get_time() - start;
            total_us += elapsed;
            if (last_error == ESP_OK) {
                successful_us += elapsed;
                successes++;
            }
            vTaskDelay(1);
        }
    }
    const size_t peak_internal_free = heap_caps_get_minimum_free_size(internal);
    const size_t peak_psram_free = heap_caps_get_minimum_free_size(psram);
    ESP_ERROR_CHECK(heap_caps_monitor_local_minimum_free_size_stop());
    printf("RESULT {\"case\":\"%s\",\"width\":%u,\"height\":%u,\"attempts\":%d,"
           "\"successes\":%u,\"last_error\":%d,\"successful_us\":%" PRId64 ","
           "\"total_us\":%" PRId64 ",\"internal_min_free\":%zu,\"psram_min_free\":%zu,"
           "\"internal_largest\":%zu,\"psram_largest\":%zu}\n",
           name, width, height, setup == ESP_OK ? ATTEMPTS : 0, successes, last_error,
           successful_us, total_us, peak_internal_free, peak_psram_free,
           heap_caps_get_largest_free_block(internal), heap_caps_get_largest_free_block(psram));
    if (successes && last_error == ESP_OK) {
        dump_rgb(name, output, capacity);
    }
    if (decoder) {
        jpeg_dec_close(decoder);
    }
    free(scratch);
    free(output);
}

void app_main(void)
{
    const size_t size = fixture_end - fixture_start;
    uint8_t *jpeg = heap_caps_aligned_alloc(16, size, psram);
    if (!jpeg) {
        printf("BENCHMARK_ERROR Input PSRAM allocation failed\n");
        return;
    }
    memcpy(jpeg, fixture_start, size);
    run_case("esp_jpeg_1_4", false, 4, jpeg, size);
    run_case("esp_new_jpeg_1_4", true, 4, jpeg, size);
    run_case("esp_jpeg_1_8", false, 8, jpeg, size);
    free(jpeg);
    printf("BENCHMARK_END\n");
}
