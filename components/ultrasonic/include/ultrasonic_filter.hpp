#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace smart_traffic::ultrasonic {

enum class Presence : std::uint8_t {
    unknown,
    absent,
    present,
};

enum class Status : std::uint8_t {
    valid,
    warming_up,
    no_echo,
    out_of_range,
    invalid_config,
    invalid_time,
};

struct Config {
    std::uint32_t sound_speed_mm_per_second;
    std::uint32_t minimum_distance_mm;
    std::uint32_t maximum_distance_mm;
    std::uint32_t presence_enter_mm;
    std::uint32_t presence_exit_mm;
    std::uint32_t detection_cooldown_ms;
};

struct Result {
    Status status;
    Presence presence;
    std::uint32_t raw_distance_mm;
    std::uint32_t filtered_distance_mm;
    bool detection_event;
};

class Filter {
public:
    explicit Filter(const Config& config);

    bool valid_config() const;
    Result echo(std::uint32_t pulse_us, std::uint64_t now_ms);
    Result timeout(std::uint64_t now_ms);

private:
    bool accept_time(std::uint64_t now_ms);
    Result fault(Status status);

    const Config config_;
    std::array<std::uint32_t, 3> samples_{};
    std::size_t sample_count_ = 0;
    std::size_t next_sample_ = 0;
    std::uint64_t last_sample_ms_ = 0;
    std::uint64_t last_detection_ms_ = 0;
    Presence presence_ = Presence::unknown;
    bool has_sample_time_ = false;
    bool has_detection_ = false;
};

}  // namespace smart_traffic::ultrasonic
