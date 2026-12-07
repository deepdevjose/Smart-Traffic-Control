#pragma once

#include <cstdint>

namespace smart_traffic::buttons {

enum class Event : std::uint8_t {
    none,
    pressed,
    released,
};

class Debouncer {
public:
    explicit Debouncer(std::uint32_t debounce_ms);

    // Samples must be taken at monotonically increasing millisecond timestamps.
    bool sample(bool pressed, std::uint64_t now_ms, Event& event);
    bool stable_known() const { return stable_known_; }
    bool stable_pressed() const { return stable_pressed_; }

private:
    const std::uint32_t debounce_ms_;
    std::uint64_t candidate_since_ms_ = 0;
    std::uint64_t last_sample_ms_ = 0;
    bool initialized_ = false;
    bool stable_known_ = false;
    bool stable_pressed_ = false;
    bool candidate_pressed_ = false;
};

}  // namespace smart_traffic::buttons
