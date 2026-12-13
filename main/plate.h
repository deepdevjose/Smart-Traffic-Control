#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { PLATE_LENGTH = 6, PLATE_HISTORY = 8, PLATE_GRID_WIDTH = 42, PLATE_GRID_HEIGHT = 14 };
typedef struct {
    char text[PLATE_LENGTH + 1];
    unsigned y_percent;
} plate_reading_t;

typedef struct {
    char text[PLATE_LENGTH + 1];
    uint64_t time_ms;
} plate_event_t;

typedef struct {
    plate_reading_t last;
    uint64_t seen_ms;
    uint32_t total;
    plate_event_t events[PLATE_HISTORY];
} plate_log_t;

typedef struct {
    plate_log_t log;
    char tracked[PLATE_LENGTH + 1];
    unsigned above_samples;
    unsigned below_samples;
    uint32_t above_red_period;
    uint32_t candidate_period;
    uint64_t crossing_ms;
    bool crossed;
} plate_tracker_t;

bool plate_read(const uint8_t *rgb, unsigned width, unsigned height, plate_reading_t *reading);
void plate_track(plate_tracker_t *tracker, const plate_reading_t *reading,
                 uint64_t frame_ms, uint32_t ns_red_period);
plate_log_t vision_plate_log(void);
