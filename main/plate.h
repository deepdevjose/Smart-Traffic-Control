#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { PLATE_LENGTH = 6, PLATE_GRID_WIDTH = 42, PLATE_GRID_HEIGHT = 14 };
enum { PLATE_COORD_SCALE = 1000 };

typedef struct {
    uint16_t left, top, right, bottom; // Normalized to PLATE_COORD_SCALE, exclusive right/bottom.
} plate_box_t;

typedef struct {
    char text[PLATE_LENGTH + 1];
    unsigned y_percent;
    unsigned x_percent;
    plate_box_t box;
    char visible_text[PLATE_LENGTH + 1]; // A question mark denotes an uncertain character.
    bool full_layout;
} plate_reading_t;

bool plate_read(const uint8_t *rgb, unsigned width, unsigned height, plate_reading_t *reading);
