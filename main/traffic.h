#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { LIGHT_OFF, LIGHT_RED, LIGHT_YELLOW, LIGHT_GREEN } light_t;
typedef enum { TRAFFIC_SMART, TRAFFIC_FIXED, TRAFFIC_BENCH } traffic_mode_t;
typedef enum { TRAFFIC_NS, TRAFFIC_EW, TRAFFIC_DIRECTIONS } traffic_direction_t;
typedef enum { TRAFFIC_CLEARANCE, TRAFFIC_GREEN, TRAFFIC_YELLOW } traffic_phase_t;

typedef struct {
    traffic_mode_t mode;
    traffic_phase_t phase;
    traffic_direction_t direction;
    uint64_t deadline_ms;
    uint32_t green_ms;
    uint32_t demand[TRAFFIC_DIRECTIONS];
    bool emergency;
    uint64_t requested_ms;
    uint32_t last_priority_delay_ms;
    uint32_t max_switch_delay_ms;
    uint32_t switches;
} traffic_t;

void traffic_init(traffic_t *traffic, traffic_mode_t mode, uint64_t now_ms);
void traffic_step(traffic_t *traffic, uint64_t now_ms, uint32_t ns_arrivals,
                  uint32_t ew_arrivals, bool priority_request);
light_t traffic_light(const traffic_t *traffic, traffic_direction_t direction);
