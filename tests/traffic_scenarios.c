#include "traffic.h"
#include <assert.h>
#include <stdio.h>

static void step(traffic_t *traffic, uint64_t now, uint32_t ns, uint32_t ew, bool request)
{
    traffic_step(traffic, now, ns, ew, request);
    const light_t ns_light = traffic_light(traffic, TRAFFIC_NS);
    const light_t ew_light = traffic_light(traffic, TRAFFIC_EW);
    assert(ns_light == LIGHT_RED || ew_light == LIGHT_RED);
    if (traffic->phase == TRAFFIC_CLEARANCE) {
        assert(ns_light == LIGHT_RED && ew_light == LIGHT_RED);
    }
}

int main(void)
{
    traffic_t traffic;
    traffic_init(&traffic, TRAFFIC_SMART, 0);
    step(&traffic, 1000, 0, 9, false);
    assert(traffic.direction == TRAFFIC_NS && traffic.green_ms == 5000);
    step(&traffic, 6002, 0, 0, false);
    assert(traffic.phase == TRAFFIC_YELLOW && traffic.max_switch_delay_ms == 2);
    step(&traffic, 8002, 0, 0, false);
    assert(traffic.phase == TRAFFIC_CLEARANCE);
    step(&traffic, 9002, 0, 0, false);
    assert(traffic.direction == TRAFFIC_EW && traffic.green_ms == 15000);
    puts("Smart: low demand 5 s, high demand 15 s");

    step(&traffic, 11002, 0, 0, true);
    assert(traffic.emergency && traffic.phase == TRAFFIC_YELLOW);
    step(&traffic, 13002, 0, 0, false);
    assert(traffic.phase == TRAFFIC_CLEARANCE);
    step(&traffic, 14002, 0, 0, false);
    assert(traffic.direction == TRAFFIC_NS && traffic.phase == TRAFFIC_GREEN);
    assert(traffic.last_priority_delay_ms == 3000);
    step(&traffic, 24002, 0, 0, false);
    assert(!traffic.emergency && traffic.phase == TRAFFIC_YELLOW);
    step(&traffic, 26002, 0, 0, false);
    step(&traffic, 27002, 0, 0, false);
    assert(traffic.direction == TRAFFIC_EW && traffic.phase == TRAFFIC_GREEN);
    puts("Priority from EW green: yellow, all-red, NS green, normal service resumes");

    traffic_init(&traffic, TRAFFIC_FIXED, 0);
    step(&traffic, 1000, 10, 10, false);
    assert(traffic.green_ms == 10000);
    step(&traffic, 9000, 0, 0, true);
    assert(traffic.emergency && traffic.last_priority_delay_ms == 0);
    assert(traffic.deadline_ms == 19000);
    step(&traffic, 9500, 0, 0, true);
    assert(traffic.deadline_ms == 19000);
    puts("Fixed: 10 s independent of demand; active NS green extends for priority");

    traffic_init(&traffic, TRAFFIC_SMART, 0);
    step(&traffic, 1000, 0, 0, false);
    step(&traffic, 6000, 0, 0, false);
    step(&traffic, 7000, 0, 0, true);
    assert(traffic.phase == TRAFFIC_YELLOW);
    step(&traffic, 8000, 0, 0, false);
    assert(traffic.phase == TRAFFIC_CLEARANCE);
    step(&traffic, 9000, 0, 0, false);
    assert(traffic.phase == TRAFFIC_GREEN && traffic.direction == TRAFFIC_NS);
    assert(traffic.last_priority_delay_ms == 2000);
    puts("Priority during NS yellow: clears the intersection before restoring NS green");
}
