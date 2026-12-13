#include "diagnostics.h"
#include "traffic_history.h"
#include "traffic_analytics.h"
#include "ultrasonic_passage.h"
#include "esp_check.h"
#include "driver/rmt_rx.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static ultrasonic_result_t latest = { .echo_us = -1 };
static QueueHandle_t events;
static rmt_channel_handle_t receiver;

static bool echo_done(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event, void *ctx)
{
    BaseType_t woke = pdFALSE;
    xQueueSendFromISR(events, event, &woke);
    return woke == pdTRUE;
}

static int pulse_width(const rmt_rx_done_event_data_t *event)
{
    for (size_t i = 0; i < event->num_symbols; i++) {
        const rmt_symbol_word_t symbol = event->received_symbols[i];
        if (symbol.level0 && symbol.duration0 >= 116 && symbol.duration0 <= 23324) {
            return symbol.duration0;
        }
        if (symbol.level1 && symbol.duration1 >= 116 && symbol.duration1 <= 23324) {
            return symbol.duration1;
        }
    }
    return -1;
}

static void ultrasonic_task(void *ctx)
{
    rmt_symbol_word_t symbols[64];
    const rmt_receive_config_t config = {
        .signal_range_min_ns = 2000,
        .signal_range_max_ns = 25000000,
    };
    ultrasonic_result_t result = { .echo_us = -1 };
    ultrasonic_passage_t passage = {0};
    north_south_sample_t first = {0};

    for (;;) {
        rmt_rx_done_event_data_t event;
        int echo = -1;
        uint64_t sample_ms = 0;
        north_south_sample_t sample = {0};
        if (rmt_receive(receiver, symbols, sizeof(symbols), &config) == ESP_OK) {
            sample = north_south_sample();
            sample_ms = esp_timer_get_time() / 1000;
            gpio_set_level(PIN_TRIG, 1);
            esp_rom_delay_us(12);
            gpio_set_level(PIN_TRIG, 0);
            if (xQueueReceive(events, &event, pdMS_TO_TICKS(80))) {
                echo = pulse_width(&event);
            } else {
                // A disconnected ECHO may never start an RMT transaction.
                rmt_disable(receiver);
                xQueueReset(events);
                rmt_enable(receiver);
            }
        }

        result.echo_us = echo;
        if (echo < 0) {
            result.missing++;
        } else {
            result.valid++;
        }
        const bool had_candidate = passage.near_sample;
        const ultrasonic_event_t detected = ultrasonic_passage_sample(&passage, echo, sample_ms, sample.red_period);
        if (!had_candidate && passage.near_sample) first = sample;
        if (detected != NO_PASSAGE) {
            traffic_history_record(passage.first_near_ms, detected == RED_LIGHT_PASSAGE);
            const bool covered = first.signal != LIGHT_OFF && first.signal == sample.signal &&
                first.red_period == sample.red_period;
            if (!diagnostics_bench_mode()) analytics_emit((analytics_event_t){
                .kind = EVENT_VEHICLE, .approach = TRAFFIC_NS, .uptime_ms = passage.first_near_ms,
                .signal = first.signal, .phase = first.phase, .red_period = first.red_period,
                .flags = (detected == RED_LIGHT_PASSAGE ? ANALYTICS_ON_RED : 0) |
                    (covered ? 0 : ANALYTICS_SIGNAL_UNKNOWN),
            });
        }
        result.present = passage.present;
        result.detections = passage.detections;
        portENTER_CRITICAL(&lock);
        latest = result;
        portEXIT_CRITICAL(&lock);
        vTaskDelay(pdMS_TO_TICKS(60));
    }
}

esp_err_t ultrasonic_init(void)
{
    const gpio_config_t trigger = { .pin_bit_mask = BIT64(PIN_TRIG), .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&trigger), "HC-SR04", "TRIG");
    gpio_set_level(PIN_TRIG, 0);

    events = xQueueCreate(1, sizeof(rmt_rx_done_event_data_t));
    if (!events) {
        return ESP_ERR_NO_MEM;
    }
    const rmt_rx_channel_config_t config = {
        .gpio_num = PIN_ECHO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 1000000,
        .mem_block_symbols = 64,
    };
    esp_err_t err = rmt_new_rx_channel(&config, &receiver);
    if (err == ESP_OK) {
        const rmt_rx_event_callbacks_t callbacks = { .on_recv_done = echo_done };
        err = rmt_rx_register_event_callbacks(receiver, &callbacks, NULL);
    }
    if (err == ESP_OK) {
        err = rmt_enable(receiver);
        if (err == ESP_OK) {
            if (xTaskCreate(ultrasonic_task, "ultrasonic", 4096, NULL, 5, NULL) == pdPASS) {
                return ESP_OK;
            }
            rmt_disable(receiver);
            err = ESP_ERR_NO_MEM;
        }
    }
    if (receiver) {
        rmt_del_channel(receiver);
    }
    vQueueDelete(events);
    return err;
}

ultrasonic_result_t ultrasonic_result(void)
{
    portENTER_CRITICAL(&lock);
    ultrasonic_result_t result = latest;
    portEXIT_CRITICAL(&lock);
    return result;
}
