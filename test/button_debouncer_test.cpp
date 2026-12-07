#include <cassert>
#include <cstdint>

#include "button_debouncer.hpp"

using smart_traffic::buttons::Debouncer;
using smart_traffic::buttons::Event;

static void expect(Debouncer& input, bool pressed, std::uint64_t time, Event expected)
{
    Event event = Event::none;
    assert(input.sample(pressed, time, event));
    assert(event == expected);
}

int main()
{
    Debouncer button(20);
    expect(button, false, 0, Event::none);
    expect(button, true, 10, Event::none);
    expect(button, false, 15, Event::none);
    expect(button, true, 18, Event::none);
    expect(button, true, 37, Event::none);
    expect(button, true, 38, Event::pressed);
    expect(button, true, 100, Event::none);
    expect(button, false, 101, Event::none);
    expect(button, true, 110, Event::none);
    expect(button, false, 111, Event::none);
    expect(button, false, 131, Event::released);

    Debouncer held_at_boot(20);
    expect(held_at_boot, true, 500, Event::none);
    assert(!held_at_boot.stable_known());
    expect(held_at_boot, true, 520, Event::pressed);
    assert(held_at_boot.stable_known() && held_at_boot.stable_pressed());

    Event event = Event::pressed;
    assert(!held_at_boot.sample(false, 519, event));
    assert(event == Event::none);
    expect(held_at_boot, false, 521, Event::none);
    expect(held_at_boot, false, 541, Event::released);

    Debouncer invalid(0);
    assert(!invalid.sample(true, 0, event));
    assert(event == Event::none);

    Debouncer released_at_boot(20);
    expect(released_at_boot, false, 0, Event::none);
    assert(!released_at_boot.stable_known());
    expect(released_at_boot, false, 20, Event::none);
    assert(released_at_boot.stable_known() && !released_at_boot.stable_pressed());
}
