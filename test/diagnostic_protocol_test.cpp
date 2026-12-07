#include <cassert>
#include <cstring>

#include "protocol.hpp"

using diagnostic::Action;
using diagnostic::Device;
using diagnostic::Parsed;

static Parsed parse(const char* text)
{
    char buffer[128] = {};
    assert(std::strlen(text) < sizeof(buffer));
    std::strcpy(buffer, text);
    return diagnostic::parse_command(buffer);
}

int main()
{
    assert(parse(" ").action == Action::empty);
    assert(parse("help").action == Action::help);
    assert(parse("status").action == Action::status);
    auto result = parse("led red high 5000");
    assert(result.action == Action::test && result.command.device == Device::red);
    assert(result.command.arg1 == 1 && result.command.arg2 == 5000);
    assert(parse("led red high 0").action == Action::invalid);
    assert(parse("led red high 5001").action == Action::invalid);
    assert(parse("led red high 4294967296").action == Action::invalid);
    assert(parse("led camera high 100").action == Action::invalid);
    result = parse("button ew low floating 25");
    assert(result.action == Action::test && result.command.device == Device::button_ew);
    assert(result.command.arg1 == 0 && result.command.arg2 == 0 && result.command.arg3 == 25);
    assert(parse("button ns low up 0").action == Action::invalid);
    assert(parse("button ns low both 25").action == Action::invalid);
    result = parse("ultrasonic 100 150 1000");
    assert(result.action == Action::test && result.command.device == Device::ultrasonic);
    assert(result.command.arg1 == 100 && result.command.arg2 == 150 && result.command.arg3 == 1000);
    assert(parse("buzzer -1").action == Action::invalid);
    assert(parse("buzzer 5001").action == Action::invalid);
    result = parse("stop button-emergency");
    assert(result.action == Action::test && result.command.stop);
    assert(result.command.device == Device::button_emergency);
    assert(parse("stop camera").action == Action::invalid);
    result = parse("confirm green pass");
    assert(result.action == Action::confirm && result.pass && result.command.device == Device::green);
    assert(parse("confirm green maybe").action == Action::invalid);
    assert(parse("led red high 10 extra extra extra").action == Action::invalid);
}
