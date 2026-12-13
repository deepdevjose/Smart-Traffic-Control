#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/gpio.h"
#include "traffic.h"

enum {
    PIN_TRIG = 4, PIN_ECHO = 5,
    PIN_EMERGENCY = 6, PIN_NS = 7, PIN_EW = 13,
    PIN_TFT_RESET = 8, PIN_TFT_DC = 9, PIN_TFT_CS = 10,
    PIN_TFT_MOSI = 11, PIN_TFT_SCK = 12,
    PIN_RED = 15, PIN_YELLOW = 16, PIN_GREEN = 17, PIN_BUZZER = 18
};

enum { BUTTON_COUNT = 3 };
typedef struct {
    bool pressed;
    unsigned presses;
} button_result_t;

typedef struct {
    int echo_us;
    bool present;
    unsigned detections;
    unsigned valid;
    unsigned missing;
} ultrasonic_result_t;

typedef enum {
    CAMERA_WAITING, CAMERA_OPENING, CAMERA_STREAMING, CAMERA_RECEIVING, CAMERA_FAILED
} camera_phase_t;

typedef struct {
    camera_phase_t phase;
    esp_err_t error;
    unsigned width, height, frames, bytes, frames_received_total;
} camera_result_t;

typedef enum { TEST_LAMPS, TEST_BUZZER, TEST_TFT } test_id_t;

esp_err_t buttons_init(void);
void buttons_sample(int64_t now, button_result_t results[BUTTON_COUNT]);
esp_err_t ultrasonic_init(void);
ultrasonic_result_t ultrasonic_result(void);
esp_err_t lamps_init(void);
void lamps_set(light_t light);
light_t lamps_test_step(int64_t elapsed_us);
esp_err_t buzzer_init(void);
bool buzzer_test_step(int64_t elapsed_us);
esp_err_t tft_init(void);
esp_err_t tft_show_pattern(void);
typedef void (*tft_row_fn)(int y, uint8_t row[256], const void *context);
esp_err_t tft_draw(tft_row_fn draw_row, const void *context);
esp_err_t tft_show_traffic(const traffic_t *traffic, unsigned vehicles,
                           unsigned simulated_ew, unsigned remaining_s);
esp_err_t camera_init(void);
camera_result_t camera_result(void);
enum { CAMERA_JPEG_CAPACITY = 256 * 1024 };
size_t camera_copy_jpeg(uint8_t *buffer, uint32_t *sequence, uint64_t *time_ms);
size_t camera_copy_red_jpeg(uint8_t *buffer, uint32_t red_period, uint64_t *time_ms);
typedef struct {
    uint32_t red_period;
    light_t signal;
    traffic_phase_t phase;
} north_south_sample_t;

north_south_sample_t north_south_sample(void);
esp_err_t camera_web_start(void);

esp_err_t web_start(void);
bool diagnostics_bench_mode(void);
bool diagnostics_queue_test(test_id_t test);
int diagnostics_json(char *buffer, size_t size);
