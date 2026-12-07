#pragma once

#include <cstdint>

namespace diagnostic {

enum class Device : std::uint8_t {
    red, yellow, green, button_emergency, button_ns, button_ew,
    ultrasonic, buzzer, display, camera, system, count
};

struct Command {
    Device device{};
    std::uint32_t arg1{};
    std::uint32_t arg2{};
    std::uint32_t arg3{};
    bool stop{};
    std::uint32_t generation{};
};

enum class Action : std::uint8_t { empty, invalid, help, status, confirm, test };

struct Parsed {
    Action action = Action::invalid;
    Command command{};
    bool pass = false;
};

const char* device_name(Device device);
Parsed parse_command(char* line);

}  // namespace diagnostic
