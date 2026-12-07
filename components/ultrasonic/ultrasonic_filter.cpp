#include "ultrasonic_filter.hpp"

#include <algorithm>
#include <limits>

namespace smart_traffic::ultrasonic {

Filter::Filter(const Config& config) : config_(config) {}

bool Filter::valid_config() const
{
    return config_.sound_speed_mm_per_second != 0 &&
           config_.minimum_distance_mm != 0 &&
           config_.minimum_distance_mm <= config_.presence_enter_mm &&
           config_.presence_enter_mm < config_.presence_exit_mm &&
           config_.presence_exit_mm <= config_.maximum_distance_mm;
}

bool Filter::accept_time(std::uint64_t now_ms)
{
    if (has_sample_time_ && now_ms < last_sample_ms_) {
        return false;
    }
    last_sample_ms_ = now_ms;
    has_sample_time_ = true;
    return true;
}

Result Filter::fault(Status status)
{
    sample_count_ = 0;
    next_sample_ = 0;
    presence_ = Presence::unknown;
    return {status, presence_, 0, 0, false};
}

Result Filter::echo(std::uint32_t pulse_us, std::uint64_t now_ms)
{
    if (!valid_config()) {
        return fault(Status::invalid_config);
    }
    if (!accept_time(now_ms)) {
        return fault(Status::invalid_time);
    }

    const std::uint64_t distance =
        static_cast<std::uint64_t>(pulse_us) * config_.sound_speed_mm_per_second / 2000000;
    if (pulse_us == 0 || distance > std::numeric_limits<std::uint32_t>::max() ||
        distance < config_.minimum_distance_mm || distance > config_.maximum_distance_mm) {
        return fault(Status::out_of_range);
    }

    const auto raw = static_cast<std::uint32_t>(distance);
    samples_[next_sample_] = raw;
    next_sample_ = (next_sample_ + 1) % samples_.size();
    if (sample_count_ < samples_.size()) {
        ++sample_count_;
    }
    if (sample_count_ < samples_.size()) {
        return {Status::warming_up, Presence::unknown, raw, 0, false};
    }

    auto sorted = samples_;
    std::sort(sorted.begin(), sorted.end());
    const std::uint32_t filtered = sorted[1];
    const Presence previous = presence_;
    if (filtered <= config_.presence_enter_mm) {
        presence_ = Presence::present;
    } else if (filtered >= config_.presence_exit_mm) {
        presence_ = Presence::absent;
    }

    bool event = false;
    if (presence_ == Presence::present && previous != Presence::present &&
        (!has_detection_ || now_ms - last_detection_ms_ >= config_.detection_cooldown_ms)) {
        event = true;
        last_detection_ms_ = now_ms;
        has_detection_ = true;
    }
    return {Status::valid, presence_, raw, filtered, event};
}

Result Filter::timeout(std::uint64_t now_ms)
{
    if (!valid_config()) {
        return fault(Status::invalid_config);
    }
    if (!accept_time(now_ms)) {
        return fault(Status::invalid_time);
    }
    return fault(Status::no_echo);
}

}  // namespace smart_traffic::ultrasonic
