#include "button_debouncer.hpp"

namespace smart_traffic::buttons {

Debouncer::Debouncer(std::uint32_t debounce_ms) : debounce_ms_(debounce_ms) {}

bool Debouncer::sample(bool pressed, std::uint64_t now_ms, Event& event)
{
    event = Event::none;
    if (debounce_ms_ == 0 || (initialized_ && now_ms < last_sample_ms_)) {
        return false;
    }

    if (!initialized_ || pressed != candidate_pressed_) {
        candidate_pressed_ = pressed;
        candidate_since_ms_ = now_ms;
    }
    initialized_ = true;
    last_sample_ms_ = now_ms;

    if (candidate_pressed_ != stable_pressed_ &&
        now_ms - candidate_since_ms_ >= debounce_ms_) {
        stable_pressed_ = candidate_pressed_;
        event = stable_pressed_ ? Event::pressed : Event::released;
    }
    if (now_ms - candidate_since_ms_ >= debounce_ms_) {
        stable_known_ = true;
    }
    return true;
}

}  // namespace smart_traffic::buttons
