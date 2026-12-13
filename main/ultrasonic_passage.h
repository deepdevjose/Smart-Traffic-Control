#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { NO_PASSAGE, VEHICLE_PASSAGE, RED_LIGHT_PASSAGE } ultrasonic_event_t;

typedef struct {
    bool present;
    unsigned detections;
    unsigned consecutive_far;
    bool near_sample;
    uint64_t first_near_ms;
    uint32_t first_near_red_period;
} ultrasonic_passage_t;

ultrasonic_event_t ultrasonic_passage_sample(ultrasonic_passage_t *state, int echo_us,
                                             uint64_t sample_ms, uint32_t ns_red_period);
