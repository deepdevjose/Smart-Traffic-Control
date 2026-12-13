#include "plate.h"
#include <string.h>

static const char symbols[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

// Rows of the six-cell test plate alphabet. The printable template shares these glyphs.
static const uint8_t glyphs[][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, // A B
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30}, // C D
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, // E F
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, // G H
    {14,4,4,4,4,4,14},     {7,2,2,2,18,18,12},     // I J
    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31}, // K L
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, // M N
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16}, // O P
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, // Q R
    {15,16,16,14,1,1,30},   {31,4,4,4,4,4,4},      // S T
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},  // U V
    {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},  // W X
    {17,17,10,4,4,4,4},     {31,1,2,4,8,16,31},     // Y Z
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},     // 0 1
    {14,17,1,2,4,8,31},     {30,1,1,14,1,1,30},     // 2 3
    {2,6,10,18,31,2,2},     {31,16,16,30,1,1,30},   // 4 5
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},      // 6 7
    {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},  // 8 9
};

typedef struct { unsigned left, right, top, bottom; } bounds_t;

static bool magenta(const uint8_t *pixel)
{
    return pixel[0] >= 115 && pixel[2] >= 85 &&
           pixel[0] >= pixel[1] + 38 && pixel[2] >= pixel[1] + 32;
}

static const uint8_t *cell(const uint8_t *rgb, unsigned width, bounds_t b,
                           unsigned x, unsigned y)
{
    const unsigned px = b.left + (2 * x + 1) * (b.right - b.left + 1) / (2 * PLATE_GRID_WIDTH);
    const unsigned py = b.top + (2 * y + 1) * (b.bottom - b.top + 1) / (2 * PLATE_GRID_HEIGHT);
    return &rgb[3 * (py * width + px)];
}

static unsigned luminance(const uint8_t *pixel)
{
    return (77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]) >> 8;
}

static unsigned cell_luminance(const uint8_t *rgb, unsigned width, bounds_t b,
                               unsigned grid_x, unsigned grid_y, int dx, int dy)
{
    // Use subpixel sampling to tolerate quarter-scale JPEG rounding at the plate border.
    const unsigned fx = 8 * b.left + (8 * (int)grid_x + 4 + dx) *
                        (b.right - b.left + 1) / PLATE_GRID_WIDTH - 4;
    const unsigned fy = 8 * b.top + (8 * (int)grid_y + 4 + dy) *
                        (b.bottom - b.top + 1) / PLATE_GRID_HEIGHT - 4;
    const unsigned ix = fx % 8, iy = fy % 8;
    const uint8_t *p = &rgb[3 * (fy / 8 * width + fx / 8)];
    const unsigned upper = luminance(p) * (8 - ix) + luminance(p + 3) * ix;
    const unsigned lower = luminance(p + 3 * width) * (8 - ix) +
                           luminance(p + 3 * width + 3) * ix;
    return (upper * (8 - iy) + lower * iy) / 64;
}

static char read_glyph(const uint8_t pattern[7], unsigned first, unsigned last, unsigned *score)
{
    unsigned best = 36, runner_up = 36;
    char found = '\0';
    for (unsigned i = first; i < last; i++) {
        unsigned distance = 0;
        for (unsigned y = 0; y < 7; y++) {
            distance += __builtin_popcount((unsigned)(pattern[y] ^ glyphs[i][y]));
        }
        if (distance < best) {
            runner_up = best;
            best = distance;
            found = symbols[i];
        } else if (distance < runner_up) {
            runner_up = distance;
        }
    }
    *score += best;
    return best <= 4 && runner_up >= best + 2 ? found : '\0';
}

bool plate_read(const uint8_t *rgb, unsigned width, unsigned height, plate_reading_t *reading)
{
    bounds_t b = { .left = width, .top = height };
    unsigned border_pixels = 0;
    for (unsigned y = 0; y < height; y++) {
        for (unsigned x = 0; x < width; x++) {
            if (!magenta(&rgb[3 * (y * width + x)])) {
                continue;
            }
            if (x < b.left) b.left = x;
            if (x > b.right) b.right = x;
            if (y < b.top) b.top = y;
            if (y > b.bottom) b.bottom = y;
            border_pixels++;
        }
    }
    if (!border_pixels || !b.left || !b.top || b.right + 1 == width || b.bottom + 1 == height) {
        return false;
    }
    const unsigned w = b.right - b.left + 1, h = b.bottom - b.top + 1;
    if (w < 55 || h < 17 || 10 * w < 26 * h || 10 * w > 35 * h) {
        return false;
    }

    unsigned magenta_samples = 0;
    for (unsigned x = 3; x < PLATE_GRID_WIDTH - 3; x += 4) {
        magenta_samples += magenta(cell(rgb, width, b, x, 0));
        magenta_samples += magenta(cell(rgb, width, b, x, PLATE_GRID_HEIGHT - 1));
    }
    if (magenta_samples < 12) {
        return false;
    }

    unsigned white = 0;
    for (unsigned i = 0; i < PLATE_LENGTH; i++) {
        white += luminance(cell(rgb, width, b, 3 + i * 6, 2));
        white += luminance(cell(rgb, width, b, 3 + i * 6, 11));
    }
    white /= 2 * PLATE_LENGTH;
    if (white < 120) {
        return false;
    }
    unsigned best = UINT32_MAX;
    bool ambiguous = false;
    for (int dy = -2; dy <= 2; dy += 2) {
        for (int dx = -2; dx <= 2; dx += 2) {
            char text[PLATE_LENGTH + 1] = {0};
            unsigned score = 0, i;
            for (i = 0; i < PLATE_LENGTH; i++) {
                uint8_t pattern[7] = {0};
                for (unsigned y = 0; y < 7; y++) {
                    for (unsigned x = 0; x < 5; x++) {
                        const unsigned luma = cell_luminance(rgb, width, b, 3 + i * 6 + x, 3 + y, dx, dy);
                        if (luma < 55 * white / 100) {
                            pattern[y] |= 1u << (4 - x);
                        }
                    }
                }
                text[i] = i < 3 ? read_glyph(pattern, 0, 26, &score) :
                                   read_glyph(pattern, 26, 36, &score);
                if (!text[i]) break;
            }
            if (i == PLATE_LENGTH && score < best) {
                best = score;
                ambiguous = false;
                memcpy(reading->text, text, sizeof(text));
            } else if (i == PLATE_LENGTH && score == best && strcmp(text, reading->text)) {
                ambiguous = true;
            }
        }
    }
    if (best == UINT32_MAX || ambiguous) {
        return false;
    }
    reading->y_percent = 50 * (b.top + b.bottom + 1) / height;
    return true;
}

void plate_track(plate_tracker_t *t, const plate_reading_t *reading,
                 uint64_t frame_ms, uint32_t ns_red_period)
{
    if (frame_ms - t->log.seen_ms > 1500 || strcmp(t->tracked, reading->text)) {
        memcpy(t->tracked, reading->text, sizeof(t->tracked));
        t->above_samples = 0;
        t->below_samples = 0;
        t->crossed = false;
    }
    t->log.last = *reading;
    t->log.seen_ms = frame_ms;
    if (t->crossed) {
        return;
    }
    if (reading->y_percent <= 46) {
        if (t->above_samples < 2) t->above_samples++;
        t->above_red_period = ns_red_period;
        t->below_samples = 0;
    } else if (reading->y_percent >= 54) {
        if (t->above_samples < 2) {
            t->crossed = true;
            return;
        }
        if (!t->below_samples++) {
            t->candidate_period = t->above_red_period == ns_red_period ? ns_red_period : 0;
            t->crossing_ms = frame_ms;
            return;
        }
        t->crossed = true;
        if (t->candidate_period && t->candidate_period == ns_red_period) {
            plate_event_t *event = &t->log.events[t->log.total++ % PLATE_HISTORY];
            memcpy(event->text, reading->text, sizeof(event->text));
            event->time_ms = t->crossing_ms;
        }
    }
}
