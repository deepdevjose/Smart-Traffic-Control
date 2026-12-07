#include <cassert>

#include "ultrasonic_filter.hpp"

using smart_traffic::ultrasonic::Config;
using smart_traffic::ultrasonic::Filter;
using smart_traffic::ultrasonic::Presence;
using smart_traffic::ultrasonic::Status;

int main()
{
    // Chosen for simple test arithmetic, not as a hardware calibration.
    const Config config{400000, 20, 2000, 100, 150, 100};
    Filter filter(config);
    assert(filter.valid_config());
    assert(filter.echo(1000, 0).status == Status::warming_up);
    assert(filter.echo(1000, 10).status == Status::warming_up);
    auto result = filter.echo(1000, 20);
    assert(result.status == Status::valid && result.raw_distance_mm == 200);
    assert(result.filtered_distance_mm == 200 && result.presence == Presence::absent);

    result = filter.echo(250, 30);
    assert(result.filtered_distance_mm == 200 && result.presence == Presence::absent);
    result = filter.echo(250, 40);
    assert(result.filtered_distance_mm == 50 && result.presence == Presence::present);
    assert(result.detection_event);
    result = filter.echo(600, 50);
    assert(result.presence == Presence::present && !result.detection_event);
    result = filter.echo(600, 60);
    assert(result.filtered_distance_mm == 120 && result.presence == Presence::present);
    filter.echo(1000, 70);
    result = filter.echo(1000, 80);
    assert(result.presence == Presence::absent);
    filter.echo(250, 90);
    result = filter.echo(250, 100);
    assert(result.presence == Presence::present && !result.detection_event);

    result = filter.timeout(110);
    assert(result.status == Status::no_echo && result.presence == Presence::unknown);
    assert(filter.echo(250, 120).status == Status::warming_up);
    assert(filter.echo(250, 130).status == Status::warming_up);
    result = filter.echo(250, 140);
    assert(result.presence == Presence::present && result.detection_event);
    result = filter.echo(0, 150);
    assert(result.status == Status::out_of_range && result.presence == Presence::unknown);
    assert(filter.echo(1000, 151).status == Status::warming_up);
    assert(filter.echo(1000, 150).status == Status::invalid_time);

    Filter band(config);
    band.echo(600, 0);
    band.echo(600, 1);
    result = band.echo(600, 2);
    assert(result.status == Status::valid && result.presence == Presence::unknown);
    assert(band.echo(10000, 3).status == Status::valid);
    assert(band.echo(10005, 4).status == Status::out_of_range);
    assert(band.echo(99, 5).status == Status::out_of_range);

    Config invalid = config;
    invalid.presence_exit_mm = invalid.presence_enter_mm;
    Filter bad(invalid);
    assert(!bad.valid_config());
    assert(bad.echo(500, 0).status == Status::invalid_config);
    assert(bad.timeout(0).status == Status::invalid_config);
    invalid = config;
    invalid.sound_speed_mm_per_second = 0;
    Filter no_speed(invalid);
    assert(no_speed.echo(500, 0).status == Status::invalid_config);
}
