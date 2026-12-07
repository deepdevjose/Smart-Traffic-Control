#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include "diagnostic.hpp"
#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "freertos/task.h"

namespace {

struct Scheduled {
    TickType_t at;
    diagnostic::Command command;
};

struct FakeQueue {
    unsigned item_size;
    unsigned capacity;
    std::deque<std::vector<unsigned char>> items;
    std::vector<Scheduled> commands;
    std::size_t next = 0;
};

struct Report {
    diagnostic::Status status;
    bool attempted;
    std::uint32_t generation;
    char text[160];
};

enum class Mode { echo, no_echo, no_tx_done };
struct Finished {};

TickType_t now;
TickType_t stop_at;
Mode mode;
std::uint32_t notifications;
std::vector<FakeQueue*> allocated;
std::vector<TickType_t> triggers;
std::vector<Report> reports;
rmt_rx_done_callback_t rx_callback;
rmt_tx_done_callback_t tx_callback;
void* rx_user;
void* tx_user;
rmt_symbol_word_t* rx_buffer;

void reset(Mode next_mode)
{
    for (auto* queue : allocated) delete queue;
    allocated.clear();
    now = 0;
    stop_at = 350;
    mode = next_mode;
    notifications = 0;
    triggers.clear();
    reports.clear();
    rx_callback = nullptr;
    tx_callback = nullptr;
    rx_user = nullptr;
    tx_user = nullptr;
    rx_buffer = nullptr;
}

void run(FakeQueue& commands)
{
    diagnostic::Context context{};
    context.ultrasonic = &commands;
    try {
        diagnostic::ultrasonic_task(&context);
        assert(false);
    } catch (const Finished&) {
    }
}

bool has_report(const char* text, bool attempted = false)
{
    for (const auto& entry : reports) {
        if (std::strstr(entry.text, text) && (!attempted || entry.attempted)) return true;
    }
    return false;
}

}  // namespace

TickType_t xTaskGetTickCount() { return now; }
std::int64_t esp_timer_get_time() { return static_cast<std::int64_t>(now) * 1000; }
TaskHandle_t xTaskGetCurrentTaskHandle() { return reinterpret_cast<TaskHandle_t>(1); }

void vTaskDelayUntil(TickType_t* previous, TickType_t increment)
{
    *previous += increment;
    now = *previous;
    if (now >= stop_at) throw Finished{};
}

int xTaskNotifyFromISR(TaskHandle_t, std::uint32_t value, eNotifyAction, BaseType_t*)
{
    notifications |= value;
    return pdTRUE;
}

int xTaskNotifyWait(std::uint32_t, std::uint32_t clear_on_exit, std::uint32_t* output, TickType_t)
{
    *output = notifications;
    notifications &= ~clear_on_exit;
    return *output ? pdTRUE : pdFALSE;
}

QueueHandle_t xQueueCreate(unsigned capacity, unsigned item_size)
{
    auto* queue = new FakeQueue{item_size, capacity, {}, {}, 0};
    allocated.push_back(queue);
    return queue;
}

int xQueueSendFromISR(QueueHandle_t handle, const void* item, BaseType_t*)
{
    auto& queue = *static_cast<FakeQueue*>(handle);
    if (queue.items.size() == queue.capacity) return pdFALSE;
    const auto* bytes = static_cast<const unsigned char*>(item);
    queue.items.emplace_back(bytes, bytes + queue.item_size);
    return pdTRUE;
}

int xQueueReceive(QueueHandle_t handle, void* item, TickType_t)
{
    auto& queue = *static_cast<FakeQueue*>(handle);
    if (!queue.commands.empty()) {
        if (queue.next == queue.commands.size() || queue.commands[queue.next].at > now) return pdFALSE;
        *static_cast<diagnostic::Command*>(item) = queue.commands[queue.next++].command;
        return pdTRUE;
    }
    if (queue.items.empty()) return pdFALSE;
    std::memcpy(item, queue.items.front().data(), queue.item_size);
    queue.items.pop_front();
    return pdTRUE;
}

int gpio_get_level(gpio_num_t pin)
{
    assert(pin == GPIO_NUM_5);
    return 0;
}

const char* esp_err_to_name(esp_err_t) { return "injected"; }

esp_err_t rmt_new_rx_channel(const rmt_rx_channel_config_t* config, rmt_channel_handle_t* result)
{
    assert(config->gpio_num == GPIO_NUM_5 && config->resolution_hz == 1000000);
    *result = reinterpret_cast<rmt_channel_handle_t>(1);
    return ESP_OK;
}

esp_err_t rmt_rx_register_event_callbacks(rmt_channel_handle_t, const rmt_rx_event_callbacks_t* callbacks, void* user)
{
    rx_callback = callbacks->on_recv_done;
    rx_user = user;
    return ESP_OK;
}

esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t* config, rmt_channel_handle_t* result)
{
    assert(config->gpio_num == GPIO_NUM_4 && config->resolution_hz == 1000000);
    *result = reinterpret_cast<rmt_channel_handle_t>(2);
    return ESP_OK;
}

esp_err_t rmt_tx_register_event_callbacks(rmt_channel_handle_t, const rmt_tx_event_callbacks_t* callbacks, void* user)
{
    tx_callback = callbacks->on_trans_done;
    tx_user = user;
    return ESP_OK;
}

esp_err_t rmt_new_copy_encoder(const rmt_copy_encoder_config_t*, rmt_encoder_handle_t* result)
{
    *result = reinterpret_cast<rmt_encoder_handle_t>(3);
    return ESP_OK;
}

esp_err_t rmt_enable(rmt_channel_handle_t) { return ESP_OK; }
esp_err_t rmt_disable(rmt_channel_handle_t) { return ESP_OK; }

esp_err_t rmt_receive(rmt_channel_handle_t, void* buffer, std::size_t, const rmt_receive_config_t*)
{
    rx_buffer = static_cast<rmt_symbol_word_t*>(buffer);
    return ESP_OK;
}

esp_err_t rmt_transmit(rmt_channel_handle_t, rmt_encoder_handle_t, const void* payload,
                       std::size_t size, const rmt_transmit_config_t* config)
{
    assert(size == sizeof(rmt_symbol_word_t) && config->flags.queue_nonblocking);
    const auto* trigger = static_cast<const rmt_symbol_word_t*>(payload);
    assert(trigger->level0 == 0 && trigger->level1 == 1 && trigger->duration1 == 10);
    triggers.push_back(now);
    if (mode != Mode::no_tx_done) {
        const rmt_tx_done_event_data_t event{1};
        tx_callback(nullptr, &event, tx_user);
    }
    if (mode == Mode::echo) {
        rx_buffer[0] = {1000, 1, 30000, 0};
        const rmt_rx_done_event_data_t event{rx_buffer, 1};
        rx_callback(nullptr, &event, rx_user);
    }
    return ESP_OK;
}

namespace diagnostic {
static void capture(Status status, bool attempted, std::uint32_t generation,
                    const char* format, va_list args)
{
    Report entry{status, attempted, generation, {}};
    std::vsnprintf(entry.text, sizeof(entry.text), format, args);
    reports.push_back(entry);
}

void report(Context&, Device, Status status, bool, bool attempted, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    capture(status, attempted, 0, format, args);
    va_end(args);
}

void report_test(Context&, Device, Status status, bool, bool attempted, std::uint32_t generation,
                 const char* format, ...)
{
    va_list args;
    va_start(args, format);
    capture(status, attempted, generation, format, args);
    va_end(args);
}
}  // namespace diagnostic

int main()
{
    using namespace diagnostic;
#ifdef CONFIG_DIAG_ULTRASONIC_VERIFIED
    reset(Mode::echo);
    FakeQueue commands{sizeof(Command), 4, {}, {
        {0, {Device::ultrasonic, 100, 150, 1000, false, 1}},
        {10, {Device::ultrasonic, 100, 150, 1000, false, 2}},
        {20, {Device::ultrasonic, 100, 150, 1000, false, 3}}}, 0};
    run(commands);
    assert(triggers.size() >= 4);
    for (std::size_t i = 1; i < triggers.size(); ++i) assert(triggers[i] - triggers[i - 1] >= 100);
    assert(has_report("status=valid raw_mm=170 filtered_mm=170"));
    assert(has_report("Valid ultrasonic sample", true));
    for (const auto& entry : reports) {
        if (entry.attempted) assert(entry.generation == 3);
    }

    reset(Mode::no_echo);
    stop_at = 100;
    FakeQueue no_echo{sizeof(Command), 4, {}, {{0, {Device::ultrasonic, 100, 150, 1000, false, 1}}}, 0};
    run(no_echo);
    assert(has_report("echo timeout: status=no_echo presence=unknown"));
    assert(!has_report("Valid ultrasonic sample", true));

    reset(Mode::no_tx_done);
    stop_at = 120;
    FakeQueue no_tx{sizeof(Command), 4, {}, {{0, {Device::ultrasonic, 100, 150, 1000, false, 1}}}, 0};
    run(no_tx);
    assert(has_report("RMT trigger completion timed out"));
    assert(triggers.size() == 1);
#else
    reset(Mode::echo);
    FakeQueue blocked{sizeof(Command), 4, {}, {{0, {Device::ultrasonic, 100, 150, 1000, false, 1}}}, 0};
    run(blocked);
    assert(triggers.empty() && allocated.empty());
    assert(has_report("electrical configuration not verified"));
#endif
    for (auto* queue : allocated) delete queue;
}
