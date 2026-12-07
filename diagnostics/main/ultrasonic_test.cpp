#include "diagnostic.hpp"
#include "echo_pulse.hpp"
#include "trigger_schedule.hpp"

#include <optional>

#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "esp_timer.h"
#include "hardware_config.hpp"
#include "sdkconfig.h"
#include "ultrasonic_filter.hpp"
#include "freertos/task.h"

namespace diagnostic {
namespace {

using smart_traffic::ultrasonic::Config;
using smart_traffic::ultrasonic::Filter;
using smart_traffic::ultrasonic::Presence;
using SensorStatus = smart_traffic::ultrasonic::Status;

struct Receiver {
    QueueHandle_t events = nullptr;
    QueueHandle_t tx_events = nullptr;
    TaskHandle_t task = nullptr;
    rmt_channel_handle_t rx = nullptr;
    rmt_channel_handle_t tx = nullptr;
    rmt_encoder_handle_t encoder = nullptr;
    bool rx_enabled = false;
    bool tx_enabled = false;
    rmt_symbol_word_t symbols[4] = {};
    rmt_symbol_word_t trigger{};
};

bool on_transmitted(rmt_channel_handle_t, const rmt_tx_done_event_data_t*, void* argument)
{
    auto& receiver = *static_cast<Receiver*>(argument);
    const std::int64_t completed_us = esp_timer_get_time();
    BaseType_t woken = pdFALSE;
    if (xQueueSendFromISR(receiver.tx_events, &completed_us, &woken) != pdTRUE) {
        xTaskNotifyFromISR(receiver.task, 2, eSetBits, &woken);
    }
    return woken == pdTRUE;
}

bool on_received(rmt_channel_handle_t, const rmt_rx_done_event_data_t* event, void* argument)
{
    auto& receiver = *static_cast<Receiver*>(argument);
    BaseType_t woken = pdFALSE;
    if (xQueueSendFromISR(receiver.events, event, &woken) != pdTRUE) {
        xTaskNotifyFromISR(receiver.task, 1, eSetBits, &woken);
    }
    return woken == pdTRUE;
}

esp_err_t init_receiver(Receiver& receiver)
{
    using namespace smart_traffic::hardware::pins;
    receiver.events = xQueueCreate(1, sizeof(rmt_rx_done_event_data_t));
    if (!receiver.events) return ESP_ERR_NO_MEM;
    receiver.tx_events = xQueueCreate(1, sizeof(std::int64_t));
    if (!receiver.tx_events) return ESP_ERR_NO_MEM;
    receiver.task = xTaskGetCurrentTaskHandle();
    rmt_rx_channel_config_t rx_config{};
    rx_config.gpio_num = ultrasonic_echo;
    rx_config.clk_src = RMT_CLK_SRC_DEFAULT;
    rx_config.resolution_hz = 1000000;
    rx_config.mem_block_symbols = 64;
    esp_err_t err = rmt_new_rx_channel(&rx_config, &receiver.rx);
    if (err != ESP_OK) return err;
    rmt_rx_event_callbacks_t callbacks{};
    callbacks.on_recv_done = on_received;
    err = rmt_rx_register_event_callbacks(receiver.rx, &callbacks, &receiver);
    if (err != ESP_OK) return err;
    rmt_tx_channel_config_t tx_config{};
    tx_config.gpio_num = ultrasonic_trigger;
    tx_config.clk_src = RMT_CLK_SRC_DEFAULT;
    tx_config.resolution_hz = 1000000;
    tx_config.mem_block_symbols = 64;
    tx_config.trans_queue_depth = 1;
    err = rmt_new_tx_channel(&tx_config, &receiver.tx);
    if (err != ESP_OK) return err;
    rmt_tx_event_callbacks_t tx_callbacks{};
    tx_callbacks.on_trans_done = on_transmitted;
    err = rmt_tx_register_event_callbacks(receiver.tx, &tx_callbacks, &receiver);
    if (err != ESP_OK) return err;
    rmt_copy_encoder_config_t encoder_config{};
    err = rmt_new_copy_encoder(&encoder_config, &receiver.encoder);
    if (err != ESP_OK) return err;
    err = rmt_enable(receiver.rx);
    if (err != ESP_OK) return err;
    receiver.rx_enabled = true;
    err = rmt_enable(receiver.tx);
    if (err != ESP_OK) return err;
    receiver.tx_enabled = true;
    receiver.trigger.level0 = 0;
    receiver.trigger.duration0 = 2;
    receiver.trigger.level1 = 1;
    receiver.trigger.duration1 = 10;
    return ESP_OK;
}

esp_err_t reset_rx(Receiver& receiver)
{
    esp_err_t err = rmt_disable(receiver.rx);
    if (err != ESP_OK) return err;
    receiver.rx_enabled = false;
    rmt_rx_done_event_data_t ignored{};
    while (xQueueReceive(receiver.events, &ignored, 0) == pdTRUE) {}
    err = rmt_enable(receiver.rx);
    if (err == ESP_OK) receiver.rx_enabled = true;
    return err;
}

esp_err_t start_measurement(Receiver& receiver)
{
    if (gpio_get_level(smart_traffic::hardware::pins::ultrasonic_echo) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    rmt_receive_config_t rx_config{};
    rx_config.signal_range_min_ns = 1000;
    rx_config.signal_range_max_ns = 30000000;
    esp_err_t err = rmt_receive(receiver.rx, receiver.symbols, sizeof(receiver.symbols), &rx_config);
    if (err != ESP_OK) return err;
    rmt_transmit_config_t tx_config{};
    tx_config.flags.queue_nonblocking = true;
    err = rmt_transmit(receiver.tx, receiver.encoder, &receiver.trigger,
                       sizeof(receiver.trigger), &tx_config);
    if (err != ESP_OK) {
        const esp_err_t reset_error = reset_rx(receiver);
        if (reset_error != ESP_OK) return reset_error;
    }
    return err;
}

std::uint32_t pulse_width(const rmt_rx_done_event_data_t& event)
{
    if (event.num_symbols >= 4) return 0;
    EchoPulse pulse;
    for (std::size_t i = 0; i < event.num_symbols; ++i) {
        const auto& symbol = event.received_symbols[i];
        pulse.add(symbol.level0, symbol.duration0);
        pulse.add(symbol.level1, symbol.duration1);
    }
    return pulse.duration_us();
}

const char* status_name(SensorStatus status)
{
    switch (status) {
    case SensorStatus::valid: return "valid";
    case SensorStatus::warming_up: return "warming_up";
    case SensorStatus::no_echo: return "no_echo";
    case SensorStatus::out_of_range: return "out_of_range";
    case SensorStatus::invalid_config: return "invalid_config";
    case SensorStatus::invalid_time: return "invalid_time";
    }
    return "invalid_status";
}

const char* presence_name(Presence presence)
{
    switch (presence) {
    case Presence::unknown: return "unknown";
    case Presence::absent: return "absent";
    case Presence::present: return "present";
    }
    return "invalid_presence";
}

}  // namespace

void ultrasonic_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    Receiver receiver;
    std::optional<Filter> filter;
    bool initialized = false;
    bool init_failed = false;
    bool running = false;
    bool measuring = false;
    bool transmitting = false;
    bool valid_reported = false;
    std::uint32_t active_generation = 0;
    std::int64_t started_us = 0;
    std::int64_t tx_started_us = 0;
    TriggerSchedule schedule;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.ultrasonic, &cmd, 0) == pdTRUE) {
            active_generation = cmd.generation;
            if (measuring) {
                const esp_err_t err = reset_rx(receiver);
                measuring = false;
                if (err != ESP_OK) {
                    init_failed = true;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                           "FAIL: RX cancellation: %s", esp_err_to_name(err));
                }
            }
            running = false;
            if (cmd.stop) {
                report(ctx, Device::ultrasonic, diagnostic::Status::not_tested, false, false, "Ultrasonic sampling stopped");
            } else if (!ultrasonic_verified) {
                report(ctx, Device::ultrasonic, diagnostic::Status::not_tested, false, false,
                       "NOT TESTED: ultrasonic electrical configuration not verified");
            } else {
                filter.emplace(Config{340000, 20, 4000, cmd.arg1, cmd.arg2, cmd.arg3});
                if (!filter->valid_config()) {
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                                "FAIL: invalid filter configuration");
                } else if (init_failed) {
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                                "FAIL: sensor initialization requires reboot");
                } else {
                    if (!initialized) {
                        const esp_err_t err = init_receiver(receiver);
                        if (err != ESP_OK) {
                            init_failed = true;
                            report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                                   "FAIL: RMT initialization: %s; reboot required", esp_err_to_name(err));
                        } else {
                            initialized = true;
                        }
                    }
                    if (initialized) {
                        running = true;
                        valid_reported = false;
                        report_test(ctx, Device::ultrasonic, diagnostic::Status::not_tested, true, false, active_generation,
                                    "Ultrasonic sampling started; verify distance against a reference");
                    }
                }
            }
        }
        std::uint32_t flags = 0;
        xTaskNotifyWait(0, UINT32_MAX, &flags, 0);
        if (flags != 0) {
            running = false;
            init_failed = true;
            if (measuring) {
                const esp_err_t err = reset_rx(receiver);
                measuring = false;
                if (err != ESP_OK) {
                    init_failed = true;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                           "FAIL: RMT overflow recovery: %s", esp_err_to_name(err));
                }
            }
            report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                        "FAIL: RMT event queue overflow");
        }
        const std::int64_t now = esp_timer_get_time();
        std::int64_t tx_completed_us = 0;
        if (initialized && xQueueReceive(receiver.tx_events, &tx_completed_us, 0) == pdTRUE) {
            if (!transmitting) {
                running = false;
                init_failed = true;
                report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                            "FAIL: unexpected RMT transmit completion");
            } else {
                transmitting = false;
                schedule.triggered(tx_completed_us);
            }
        }
        if (transmitting && now - tx_started_us >= 80000) {
            transmitting = false;
            running = false;
            init_failed = true;
            if (measuring) {
                const esp_err_t err = reset_rx(receiver);
                measuring = false;
                if (err != ESP_OK) {
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                                "FAIL: RX cancellation after TX timeout: %s", esp_err_to_name(err));
                }
            }
            report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                        "FAIL: RMT trigger completion timed out; reboot required");
        }
        if (running && !measuring && !transmitting && schedule.due(now)) {
            const esp_err_t err = start_measurement(receiver);
            if (err != ESP_OK) {
                running = false;
                report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                       "FAIL: RMT measurement: %s", esp_err_to_name(err));
            } else {
                measuring = true;
                transmitting = true;
                started_us = now;
                tx_started_us = now;
            }
        }
        if (measuring) {
            rmt_rx_done_event_data_t event{};
            if (xQueueReceive(receiver.events, &event, 0) == pdTRUE) {
                measuring = false;
                const auto pulse = pulse_width(event);
                const auto result = event.num_symbols == 0
                                        ? filter->timeout(static_cast<std::uint64_t>(now / 1000))
                                        : filter->echo(pulse, static_cast<std::uint64_t>(now / 1000));
                report(ctx, Device::ultrasonic, diagnostic::Status::not_tested, false, false,
                       "echo_us=%u status=%s raw_mm=%u filtered_mm=%u presence=%s event=%u",
                       static_cast<unsigned>(pulse), status_name(result.status),
                       static_cast<unsigned>(result.raw_distance_mm), static_cast<unsigned>(result.filtered_distance_mm),
                       presence_name(result.presence), result.detection_event ? 1U : 0U);
                if (result.status == SensorStatus::valid && !valid_reported) {
                    valid_reported = true;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::not_tested, false, true, active_generation,
                           "Valid ultrasonic sample available for comparison with a reference");
                } else if (result.status != SensorStatus::valid && result.status != SensorStatus::warming_up) {
                    valid_reported = false;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::not_tested, true, false, active_generation,
                           "Invalid ultrasonic sample; physical test remains unverified");
                }
            } else if (now - started_us >= 80000) {
                measuring = false;
                const esp_err_t err = reset_rx(receiver);
                if (err != ESP_OK) {
                    running = false;
                    init_failed = true;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::fail, true, false, active_generation,
                           "FAIL: RMT timeout recovery: %s", esp_err_to_name(err));
                } else {
                    const auto result = filter->timeout(static_cast<std::uint64_t>(now / 1000));
                    valid_reported = false;
                    report_test(ctx, Device::ultrasonic, diagnostic::Status::not_tested, true, false, active_generation,
                           "echo timeout: status=%s presence=%s",
                           status_name(result.status), presence_name(result.presence));
                }
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

}  // namespace diagnostic
