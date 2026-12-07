#include "diagnostic.hpp"

#include <array>
#include <optional>

#include "buttons.hpp"
#include "sdkconfig.h"
#include "freertos/task.h"

namespace diagnostic {
namespace {
using smart_traffic::buttons::ActiveLevel;
using smart_traffic::buttons::Button;
using smart_traffic::buttons::Config;
using smart_traffic::buttons::Event;
using smart_traffic::buttons::Input;
using smart_traffic::buttons::Pull;
}

void button_task(void* argument)
{
    auto& ctx = *static_cast<Context*>(argument);
    std::array<std::optional<Input>, 3> inputs;
    bool running[3] = {};
    bool seen[3] = {};
    bool last_raw[3] = {};
    bool last_known[3] = {};
    bool last_pressed[3] = {};
    bool pressed_seen[3] = {};
    bool released_seen[3] = {};
    bool reported_complete[3] = {};
    std::uint32_t generations[3] = {};
    const Device devices[] = {Device::button_emergency, Device::button_ns, Device::button_ew};
    const Button buttons[] = {Button::emergency, Button::north_south_demand, Button::east_west_demand};
    const bool verified[] = {button_emergency_verified, button_ns_verified, button_ew_verified};
    const char* labels[] = {"emergency", "north-south", "east-west"};
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        Command cmd{};
        if (xQueueReceive(ctx.buttons, &cmd, 0) == pdTRUE) {
            const auto index = static_cast<std::size_t>(cmd.device) -
                               static_cast<std::size_t>(Device::button_emergency);
            if (index >= inputs.size()) {
                report(ctx, Device::system, Status::fail, true, false, "FAIL: invalid button selection");
                vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
                continue;
            }
            generations[index] = cmd.generation;
            if (cmd.stop) {
                running[index] = false;
                report_test(ctx, cmd.device, Status::not_tested, true, false,
                            generations[index], "Button sampling stopped");
            } else {
                if (!verified[index]) {
                    report(ctx, cmd.device, Status::not_tested, false, false,
                           "NOT TESTED: button electrical configuration not verified");
                } else {
                    running[index] = false;
                    const auto active = cmd.arg1 ? ActiveLevel::high : ActiveLevel::low;
                    const auto pull = cmd.arg2 == 1 ? Pull::up : (cmd.arg2 == 2 ? Pull::down : Pull::floating);
                    inputs[index].emplace(Config{buttons[index], active, pull, cmd.arg3});
                    const esp_err_t err = inputs[index]->init();
                    if (err != ESP_OK) {
                        report_test(ctx, cmd.device, Status::fail, true, false, generations[index],
                               "FAIL: button GPIO: %s", esp_err_to_name(err));
                    } else {
                        seen[index] = false;
                        pressed_seen[index] = false;
                        released_seen[index] = false;
                        reported_complete[index] = false;
                        running[index] = true;
                        report_test(ctx, cmd.device, Status::not_tested, true, false, generations[index],
                               "Button sampling started; verify press and release");
                    }
                }
            }
        }
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (running[i]) {
                bool raw = false;
                Event event = Event::none;
                const esp_err_t err = inputs[i]->sample(raw, event);
                if (err != ESP_OK) {
                    running[i] = false;
                    report_test(ctx, devices[i], Status::fail, true, false, generations[i],
                           "FAIL: %s sampling: %s", labels[i], esp_err_to_name(err));
                    continue;
                }
                const bool known = inputs[i]->stable_known();
                const bool pressed = inputs[i]->stable_pressed();
                if (event == Event::pressed) pressed_seen[i] = true;
                if (event == Event::released) released_seen[i] = true;
                if (!seen[i] || raw != last_raw[i] || known != last_known[i] ||
                    (known && pressed != last_pressed[i]) || event != Event::none) {
                    report(ctx, devices[i], Status::not_tested, false, false,
                           "%s raw=%u debounced=%s event=%s", labels[i], raw ? 1U : 0U,
                           known ? (pressed ? "pressed" : "released") : "unknown",
                           event == Event::pressed ? "press" : (event == Event::released ? "release" : "none"));
                    seen[i] = true;
                    last_raw[i] = raw;
                    last_known[i] = known;
                    last_pressed[i] = pressed;
                }
                if (pressed_seen[i] && released_seen[i] && !reported_complete[i]) {
                    reported_complete[i] = true;
                    report_test(ctx, devices[i], Status::not_tested, false, true, generations[i],
                           "%s press and release observed; confirm result", labels[i]);
                }
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

}  // namespace diagnostic
