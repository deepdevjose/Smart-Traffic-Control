#include "protocol.hpp"

#include <array>
#include <cstring>

namespace diagnostic {
namespace {

constexpr std::array<const char*, static_cast<std::size_t>(Device::count)> kNames = {
    "red", "yellow", "green", "button-emergency", "button-ns", "button-ew",
    "ultrasonic", "buzzer", "display", "camera", "system"
};

bool parse_device(const char* text, Device& device)
{
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        if (std::strcmp(text, kNames[i]) == 0) {
            device = static_cast<Device>(i);
            return true;
        }
    }
    return false;
}

bool number(const char* text, std::uint32_t& result)
{
    if (*text == '\0') return false;
    std::uint32_t value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9' || value > (UINT32_MAX - (*p - '0')) / 10) return false;
        value = value * 10 + static_cast<std::uint32_t>(*p - '0');
    }
    result = value;
    return true;
}

}  // namespace

const char* device_name(Device device)
{
    const auto index = static_cast<std::size_t>(device);
    return index < kNames.size() ? kNames[index] : "invalid";
}

Parsed parse_command(char* line)
{
    char* words[6] = {};
    std::size_t count = 0;
    char* save = nullptr;
    for (char* token = strtok_r(line, " \t", &save); token != nullptr;
         token = strtok_r(nullptr, " \t", &save)) {
        if (count == 6) return {};
        words[count++] = token;
    }
    Parsed parsed{};
    if (count == 0) {
        parsed.action = Action::empty;
    } else if (count == 1 && std::strcmp(words[0], "help") == 0) {
        parsed.action = Action::help;
    } else if (count == 1 && std::strcmp(words[0], "status") == 0) {
        parsed.action = Action::status;
    } else if (count == 3 && std::strcmp(words[0], "confirm") == 0 &&
               parse_device(words[1], parsed.command.device) &&
               (std::strcmp(words[2], "pass") == 0 || std::strcmp(words[2], "fail") == 0)) {
        parsed.action = Action::confirm;
        parsed.pass = std::strcmp(words[2], "pass") == 0;
    } else if (count == 4 && std::strcmp(words[0], "led") == 0 &&
               parse_device(words[1], parsed.command.device) && parsed.command.device <= Device::green &&
               (std::strcmp(words[2], "high") == 0 || std::strcmp(words[2], "low") == 0) &&
               number(words[3], parsed.command.arg2) &&
               parsed.command.arg2 > 0 && parsed.command.arg2 <= 5000) {
        parsed.action = Action::test;
        parsed.command.arg1 = std::strcmp(words[2], "high") == 0;
    } else if (count == 5 && std::strcmp(words[0], "button") == 0 &&
               (std::strcmp(words[1], "emergency") == 0 || std::strcmp(words[1], "ns") == 0 ||
                std::strcmp(words[1], "ew") == 0) &&
               (std::strcmp(words[2], "low") == 0 || std::strcmp(words[2], "high") == 0) &&
               (std::strcmp(words[3], "up") == 0 || std::strcmp(words[3], "down") == 0 ||
                std::strcmp(words[3], "floating") == 0) &&
               number(words[4], parsed.command.arg3) &&
               parsed.command.arg3 > 0 && parsed.command.arg3 <= 1000) {
        parsed.action = Action::test;
        parsed.command.device = std::strcmp(words[1], "emergency") == 0 ? Device::button_emergency :
                                (std::strcmp(words[1], "ns") == 0 ? Device::button_ns : Device::button_ew);
        parsed.command.arg1 = std::strcmp(words[2], "high") == 0;
        parsed.command.arg2 = std::strcmp(words[3], "up") == 0 ? 1 :
                              (std::strcmp(words[3], "down") == 0 ? 2 : 0);
    } else if (count == 4 && std::strcmp(words[0], "ultrasonic") == 0 &&
               number(words[1], parsed.command.arg1) && number(words[2], parsed.command.arg2) &&
               number(words[3], parsed.command.arg3)) {
        parsed.action = Action::test;
        parsed.command.device = Device::ultrasonic;
    } else if (count == 2 && std::strcmp(words[0], "buzzer") == 0 &&
               number(words[1], parsed.command.arg1) &&
               parsed.command.arg1 > 0 && parsed.command.arg1 <= 5000) {
        parsed.action = Action::test;
        parsed.command.device = Device::buzzer;
    } else if (count == 2 && std::strcmp(words[0], "stop") == 0 &&
               parse_device(words[1], parsed.command.device) && parsed.command.device < Device::display) {
        parsed.action = Action::test;
        parsed.command.stop = true;
    }
    return parsed;
}

}  // namespace diagnostic
