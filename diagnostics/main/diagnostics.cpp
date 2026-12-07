#include "diagnostic.hpp"
#include "test_state.hpp"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_rom_sys.h"
#include "freertos/task.h"

namespace diagnostic {
namespace {

constexpr uart_port_t kConsole = UART_NUM_0;
constexpr std::size_t kDeviceCount = static_cast<std::size_t>(Device::count);
Context context;
TaskHandle_t console_handle;

void command(Context& ctx, char* line, std::array<TestState, kDeviceCount>& states)
{
    const Parsed parsed = parse_command(line);
    if (parsed.action == Action::empty) {
        return;
    }
    if (parsed.action == Action::invalid) {
        report(ctx, Device::display, Status::not_tested, false, false, "Invalid command; type help");
        return;
    }
    if (parsed.action == Action::help) {
        report(ctx, Device::display, Status::not_tested, false, false,
               "status | led red|yellow|green high|low ms | button emergency|ns|ew low|high up|down|floating ms");
        report(ctx, Device::display, Status::not_tested, false, false,
               "ultrasonic enter_mm exit_mm cooldown_ms | buzzer ms | stop device | confirm device pass|fail");
        return;
    }
    if (parsed.action == Action::status) {
        for (std::size_t i = 0; i < kDeviceCount; ++i) {
            report(ctx, static_cast<Device>(i), Status::not_tested, false, false,
                   "%s: %s", device_name(static_cast<Device>(i)), states[i].label());
        }
        report(ctx, Device::display, Status::not_tested, false, false,
               "heap_free=%u psram_free=%u psram_total=%u",
               static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
               static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
               static_cast<unsigned>(esp_psram_is_initialized() ? esp_psram_get_size() : 0));
        if (!esp_psram_is_initialized()) {
            report(ctx, Device::system, Status::fail, true, false,
                   "FAIL: PSRAM not initialized; no PSRAM available");
        }
        return;
    }
    const Device device = parsed.command.device;
    if (parsed.action == Action::confirm) {
        const auto index = static_cast<std::size_t>(device);
        if (!states[index].confirm(parsed.pass)) {
            report(ctx, device, Status::not_tested, false, false, "Confirmation rejected");
        } else {
            report(ctx, device, Status::not_tested, false, false,
                   "%s: %s", device_name(device), states[index].label());
        }
        return;
    }

    Command cmd = parsed.command;
    QueueHandle_t queue = nullptr;
    if (device <= Device::green) queue = ctx.leds;
    else if (device >= Device::button_emergency && device <= Device::button_ew) queue = ctx.buttons;
    else if (device == Device::ultrasonic) queue = ctx.ultrasonic;
    else if (device == Device::buzzer) queue = ctx.buzzer;
    if (queue == nullptr) {
        report(ctx, Device::display, Status::not_tested, false, false, "Invalid command; type help");
    } else if ((queue == ctx.leds && !ctx.leds_ready) ||
               (queue == ctx.buttons && !ctx.buttons_ready) ||
               (queue == ctx.ultrasonic && !ctx.ultrasonic_ready) ||
               (queue == ctx.buzzer && !ctx.buzzer_ready)) {
        report(ctx, cmd.device, Status::fail, true, false, "FAIL: diagnostic service unavailable");
    } else {
        const auto index = static_cast<std::size_t>(cmd.device);
        if (!states[index].begin(cmd.generation)) {
            report(ctx, cmd.device, Status::fail, true, false, "FAIL: diagnostic generation limit reached");
        } else if (xQueueSend(queue, &cmd, 0) != pdTRUE) {
            states[index].update(cmd.generation, true, true, false);
            report_test(ctx, cmd.device, Status::fail, true, false, cmd.generation, "Command queue full");
        }
    }
}

void console_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    std::array<TestState, kDeviceCount> states{};
    char line[128] = {};
    std::size_t line_size = 0;
    bool line_overflow = false;
    Message output{};
    std::size_t sent = 0;
    std::size_t length = 0;

    report(ctx, Device::display, Status::not_tested, false, false,
           "Diagnostic console ready. Type help. Peripheral GPIOs are not initialized.");
    report(ctx, Device::display, Status::not_tested, false, false,
           "heap_free=%u psram_free=%u psram_total=%u",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
           static_cast<unsigned>(esp_psram_is_initialized() ? esp_psram_get_size() : 0));
    if (!esp_psram_is_initialized()) {
        report(ctx, Device::system, Status::fail, true, false,
               "FAIL: PSRAM not initialized; no PSRAM available");
    }
    report(ctx, Device::display, Status::not_tested, false, false,
           "Electrical gates: led=%u buttons=%u/%u/%u ultrasonic=%u buzzer=%u",
           leds_verified ? 1U : 0U, button_emergency_verified ? 1U : 0U,
           button_ns_verified ? 1U : 0U, button_ew_verified ? 1U : 0U,
           ultrasonic_verified ? 1U : 0U, buzzer_verified ? 1U : 0U);
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        std::uint32_t notifications = 0;
        xTaskNotifyWait(0, UINT32_MAX, &notifications, 0);
        if (notifications != 0) {
            report(ctx, Device::system, Status::fail, true, false, "FAIL: diagnostic message queue overflow");
        }
        if (sent == length && xQueueReceive(ctx.messages, &output, 0) == pdTRUE) {
            const auto index = static_cast<std::size_t>(output.device);
            states[index].update(output.generation, output.update_status,
                                 output.status == Status::fail, output.attempted);
            length = std::strlen(output.text);
            if (length + 2 < sizeof(output.text)) {
                output.text[length++] = '\r';
                output.text[length++] = '\n';
            }
            sent = 0;
        }
        if (sent < length) {
            const int written = uart_tx_chars(kConsole, output.text + sent, length - sent);
            if (written > 0) sent += static_cast<std::size_t>(written);
            if (written < 0) {
                esp_rom_printf("FAIL: UART transmission\r\n");
                sent = length;
            }
        }
        uart_event_t uart_event{};
        for (unsigned processed = 0; processed < 8 &&
             xQueueReceive(ctx.uart_events, &uart_event, 0) == pdTRUE; ++processed) {
            if (uart_event.type == UART_FIFO_OVF || uart_event.type == UART_BUFFER_FULL) {
                const esp_err_t err = uart_flush_input(kConsole);
                line_size = 0;
                line_overflow = false;
                report(ctx, Device::system, Status::fail, true, false,
                       "FAIL: UART input overflow (flush=%s)", esp_err_to_name(err));
            } else if (uart_event.type == UART_FRAME_ERR || uart_event.type == UART_PARITY_ERR) {
                line_size = 0;
                line_overflow = true;
                report(ctx, Device::system, Status::fail, true, false, "FAIL: UART receive error");
            }
        }
        std::uint8_t ch;
        for (unsigned processed = 0; processed < 32 && uart_read_bytes(kConsole, &ch, 1, 0) == 1; ++processed) {
            if (ch == '\r' || ch == '\n') {
                if (line_overflow) {
                    report(ctx, Device::display, Status::not_tested, false, false, "Command too long");
                } else if (line_size != 0) {
                    line[line_size] = '\0';
                    command(ctx, line, states);
                }
                line_size = 0;
                line_overflow = false;
            } else if (line_size + 1 < sizeof(line) && !line_overflow) {
                line[line_size++] = static_cast<char>(ch);
            } else {
                line_overflow = true;
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

}  // namespace

namespace {
void report_v(Context& ctx, Device device, Status status, bool update_status, bool attempted,
              std::uint32_t generation, const char* format, va_list args)
{
    Message message{device, status, update_status, attempted, generation, {}};
    const int written = std::vsnprintf(message.text, sizeof(message.text) - 2, format, args);
    if (written < 0 || static_cast<std::size_t>(written) >= sizeof(message.text) - 2) {
        std::snprintf(message.text, sizeof(message.text), "FAIL: diagnostic message formatting or truncation");
        message.device = Device::system;
        message.status = Status::fail;
        message.update_status = true;
        message.attempted = false;
        message.generation = 0;
    }
    if (xQueueSend(ctx.messages, &message, 0) != pdTRUE && console_handle != nullptr) {
        xTaskNotify(console_handle, 1, eSetBits);
    }
}
}  // namespace

void report(Context& ctx, Device device, Status status, bool update_status,
            bool attempted, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    report_v(ctx, device, status, update_status, attempted, 0, format, args);
    va_end(args);
}

void report_test(Context& ctx, Device device, Status status, bool update_status, bool attempted,
                 std::uint32_t generation, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    report_v(ctx, device, status, update_status, attempted, generation, format, args);
    va_end(args);
}

}  // namespace diagnostic

extern "C" void app_main()
{
    using namespace diagnostic;
    const esp_err_t uart_error = uart_driver_install(UART_NUM_0, 512, 0, 8, &context.uart_events, 0);
    if (uart_error != ESP_OK) {
        esp_rom_printf("FAIL: console initialization (%d)\r\n", uart_error);
        return;
    }
    context.messages = xQueueCreate(32, sizeof(Message));
    context.leds = xQueueCreate(4, sizeof(Command));
    context.buttons = xQueueCreate(4, sizeof(Command));
    context.ultrasonic = xQueueCreate(4, sizeof(Command));
    context.buzzer = xQueueCreate(4, sizeof(Command));
    if (!context.messages || !context.leds || !context.buttons || !context.ultrasonic || !context.buzzer) {
        const char error[] = "FAIL: queue allocation\r\n";
        uart_tx_chars(UART_NUM_0, error, sizeof(error) - 1);
        return;
    }
    context.leds_ready = xTaskCreate(led_task, "diag-led", 3072, &context, 4, nullptr) == pdPASS;
    context.buttons_ready = xTaskCreate(button_task, "diag-buttons", 4096, &context, 4, nullptr) == pdPASS;
    context.ultrasonic_ready = xTaskCreate(ultrasonic_task, "diag-sensor", 4096, &context, 4, nullptr) == pdPASS;
    context.buzzer_ready = xTaskCreate(buzzer_task, "diag-buzzer", 3072, &context, 4, nullptr) == pdPASS;
    if (!context.leds_ready || !context.buttons_ready || !context.ultrasonic_ready || !context.buzzer_ready) {
        report(context, Device::system, Status::fail, true, false, "FAIL: diagnostic task creation");
    }
    if (xTaskCreate(console_task, "diag-console", 4096, &context, 3, &console_handle) != pdPASS) {
        esp_rom_printf("FAIL: console task creation\r\n");
    }
}
