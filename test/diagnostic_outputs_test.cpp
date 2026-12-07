#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

#include "diagnostic.hpp"
#include "driver/gpio.h"

namespace {

struct Scheduled {
    TickType_t at;
    diagnostic::Command command;
};

struct Write {
    TickType_t at;
    gpio_num_t pin;
    std::uint32_t level;
    bool failed;
};

struct Report {
    diagnostic::Device device;
    diagnostic::Status status;
    bool attempted;
    std::uint32_t generation;
    char text[160];
};

struct FakeQueue {
    std::vector<Scheduled> commands;
    std::size_t next = 0;
};

TickType_t now;
TickType_t stop_at;
gpio_num_t fail_pin = GPIO_NUM_15;
std::uint32_t fail_level;
TickType_t fail_at;
unsigned failures_left;
unsigned configurations;
std::vector<Write> writes;
std::vector<Report> reports;

struct Finished {};

void reset()
{
    now = 0;
    stop_at = 100;
    failures_left = 0;
    configurations = 0;
    writes.clear();
    reports.clear();
}

void run(void (*task)(void*), FakeQueue& queue, bool led)
{
    diagnostic::Context context{};
    if (led) context.leds = &queue;
    else context.buzzer = &queue;
    try {
        task(&context);
        assert(false);
    } catch (const Finished&) {
    }
}

bool has_report(diagnostic::Device device, diagnostic::Status status, const char* text)
{
    for (const auto& entry : reports) {
        if (entry.device == device && entry.status == status && std::strstr(entry.text, text)) return true;
    }
    return false;
}

bool has_attempted(diagnostic::Device device)
{
    for (const auto& entry : reports) {
        if (entry.device == device && entry.attempted) return true;
    }
    return false;
}

}  // namespace

TickType_t xTaskGetTickCount() { return now; }
std::int64_t esp_timer_get_time() { return static_cast<std::int64_t>(now) * 1000; }

void vTaskDelayUntil(TickType_t* previous, TickType_t increment)
{
    *previous += increment;
    now = *previous;
    if (now >= stop_at) throw Finished{};
}

int xQueueReceive(QueueHandle_t handle, void* item, TickType_t)
{
    auto& queue = *static_cast<FakeQueue*>(handle);
    if (queue.next == queue.commands.size() || queue.commands[queue.next].at > now) return pdFALSE;
    *static_cast<diagnostic::Command*>(item) = queue.commands[queue.next++].command;
    return pdTRUE;
}

esp_err_t gpio_set_level(gpio_num_t pin, std::uint32_t level)
{
    const bool fail = failures_left != 0 && pin == fail_pin && level == fail_level && now >= fail_at;
    if (fail) --failures_left;
    writes.push_back({now, pin, level, fail});
    return fail ? ESP_FAIL : ESP_OK;
}

esp_err_t gpio_config(const gpio_config_t*)
{
    ++configurations;
    return ESP_OK;
}

const char* esp_err_to_name(esp_err_t) { return "injected"; }

namespace diagnostic {
static void capture(Device device, Status status, bool attempted, std::uint32_t generation,
                    const char* format, va_list args)
{
    Report entry{device, status, attempted, generation, {}};
    std::vsnprintf(entry.text, sizeof(entry.text), format, args);
    reports.push_back(entry);
}

void report(Context&, Device device, Status status, bool, bool attempted, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    capture(device, status, attempted, 0, format, args);
    va_end(args);
}

void report_test(Context&, Device device, Status status, bool, bool attempted, std::uint32_t generation,
                 const char* format, ...)
{
    va_list args;
    va_start(args, format);
    capture(device, status, attempted, generation, format, args);
    va_end(args);
}
}  // namespace diagnostic

int main()
{
    using namespace diagnostic;
#if defined(CONFIG_DIAG_LEDS_VERIFIED) && defined(CONFIG_DIAG_BUZZER_VERIFIED)
    reset();
    FakeQueue interrupted{{{0, {Device::red, 1, 50, 0, false, 1}},
                           {10, {Device::green, 1, 20, 0, false, 2}}}};
    run(led_task, interrupted, true);
    assert(has_report(Device::red, Status::not_tested, "interrupted"));
    assert(!has_attempted(Device::red));
    assert(has_attempted(Device::green));
    for (const auto& entry : reports) {
        if (entry.device == Device::red) assert(entry.generation == 1);
        if (entry.device == Device::green) assert(entry.generation == 2);
    }

    reset();
    fail_pin = GPIO_NUM_15;
    fail_level = 0;
    fail_at = 10;
    failures_left = 1;
    FakeQueue led_failure{{{0, {Device::red, 1, 10, 0, false}}}};
    run(led_task, led_failure, true);
    assert(has_report(Device::red, Status::fail, "shutdown"));
    assert(!has_attempted(Device::red));
    bool retried_red_off = false;
    for (const auto& write : writes) {
        if (write.pin == GPIO_NUM_15 && write.level == 0 && write.at > 10 && !write.failed) retried_red_off = true;
    }
    assert(retried_red_off);

    reset();
    fail_pin = GPIO_NUM_15;
    fail_level = 0;
    fail_at = 10;
    failures_left = 1;
    FakeQueue switch_failure{{{0, {Device::red, 1, 50, 0, false}},
                              {10, {Device::green, 1, 50, 0, false}}}};
    run(led_task, switch_failure, true);
    assert(has_report(Device::red, Status::fail, "shutdown"));
    assert(has_report(Device::green, Status::fail, "previous LED"));
    for (const auto& write : writes) assert(!(write.pin == GPIO_NUM_17 && write.level == 1));

    reset();
    fail_pin = GPIO_NUM_18;
    fail_level = 0;
    fail_at = 10;
    failures_left = 1;
    FakeQueue buzzer_failure{{{0, {Device::buzzer, 10, 0, 0, false}}}};
    run(buzzer_task, buzzer_failure, false);
    assert(has_report(Device::buzzer, Status::fail, "shutdown"));
    assert(!has_attempted(Device::buzzer));
    bool retried_buzzer_off = false;
    for (const auto& write : writes) {
        if (write.pin == GPIO_NUM_18 && write.level == 0 && write.at > 10 && !write.failed) retried_buzzer_off = true;
    }
    assert(retried_buzzer_off);
#else
    reset();
    FakeQueue led{{{0, {Device::red, 1, 20, 0, false}}}};
    run(led_task, led, true);
    assert(writes.empty() && configurations == 0);
    assert(has_report(Device::red, Status::not_tested, "not verified"));
    assert(!has_attempted(Device::red));

    reset();
    FakeQueue buzzer{{{0, {Device::buzzer, 20, 0, 0, false}}}};
    run(buzzer_task, buzzer, false);
    assert(writes.empty() && configurations == 0);
    assert(has_report(Device::buzzer, Status::not_tested, "not verified"));
    assert(!has_attempted(Device::buzzer));
#endif
}
