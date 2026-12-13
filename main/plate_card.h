#pragma once

#include "plate.h"

enum { CARD_IMAGE_CAPACITY = 240 * 160 };

typedef struct {
    uint8_t luma[CARD_IMAGE_CAPACITY];
    uint8_t visited[(CARD_IMAGE_CAPACITY + 7) / 8];
    uint16_t queue[CARD_IMAGE_CAPACITY];
} plate_card_workspace_t;

// A detected sign can return an empty plate string when OCR is uncertain.
bool plate_card_read(const uint8_t *rgb, unsigned width, unsigned height,
                     plate_card_workspace_t *workspace, plate_reading_t *reading);
