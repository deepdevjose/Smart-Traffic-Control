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
    return pixel[0] >= 85 && pixel[2] >= 58 &&
           pixel[0] >= pixel[1] + 30 && pixel[2] >= pixel[1] + 22;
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

static bool find_border(const uint8_t *rgb, unsigned width, unsigned height, bounds_t *border)
{
    unsigned best = 0;
    const unsigned min_width = width / 4;
    for (unsigned y = 0; y < height; y++) {
        unsigned left = 0, right = 0, length = 0;
        for (unsigned x = 0; x <= width; x++) {
            if (x < width && magenta(&rgb[3 * (y * width + x)])) {
                if (!length) left = x;
                right = x;
                length++;
                continue;
            }
            if (!length || (x < width && x - right <= 1)) continue;
            const unsigned w = right - left + 1;
            if (w >= min_width && 5 * length >= 4 * w) {
                for (unsigned bottom = y + 2 * w / 7; bottom < height && bottom <= y + 2 * w / 5; bottom++) {
                    const bounds_t candidate = {left, right, y, bottom};
                    unsigned horizontal = 0, vertical = 0;
                    for (unsigned grid_x = 4; grid_x < PLATE_GRID_WIDTH - 4; grid_x += 4) {
                        horizontal += magenta(cell(rgb, width, candidate, grid_x, 0));
                        horizontal += magenta(cell(rgb, width, candidate, grid_x, PLATE_GRID_HEIGHT - 1));
                    }
                    if (horizontal < 13) continue;
                    for (unsigned grid_y = 2; grid_y < PLATE_GRID_HEIGHT - 2; grid_y += 2) {
                        vertical += magenta(cell(rgb, width, candidate, 0, grid_y));
                        vertical += magenta(cell(rgb, width, candidate, PLATE_GRID_WIDTH - 1, grid_y));
                    }
                    if (vertical < 5) continue;
                    unsigned paper = 0;
                    for (unsigned grid_x = 8; grid_x < 40; grid_x += 12) {
                        const uint8_t *upper = cell(rgb, width, candidate, grid_x, 2);
                        const uint8_t *lower = cell(rgb, width, candidate, grid_x, 11);
                        paper += !magenta(upper) && luminance(upper) >= 72;
                        paper += !magenta(lower) && luminance(lower) >= 72;
                    }
                    if (paper < 4) continue;
                    const unsigned target_height = (w + 1) / 3;
                    const unsigned h = bottom - y + 1;
                    const unsigned error = h > target_height ? h - target_height : target_height - h;
                    const unsigned score = 4 * horizontal + 4 * vertical + 2 * paper;
                    if (score > error && score - error > best) {
                        best = score - error;
                        *border = candidate;
                    }
                }
            }
            length = 0;
        }
    }
    return best != 0;
}

bool plate_read(const uint8_t *rgb, unsigned width, unsigned height, plate_reading_t *reading)
{
    bounds_t b;
    if (width < 96 || !find_border(rgb, width, height, &b)) {
        return false;
    }

    unsigned white = 0;
    for (unsigned i = 0; i < PLATE_LENGTH; i++) {
        white += luminance(cell(rgb, width, b, 3 + i * 6, 2));
        white += luminance(cell(rgb, width, b, 3 + i * 6, 11));
    }
    white /= 2 * PLATE_LENGTH;
    *reading = (plate_reading_t){
        .x_percent = 50 * (b.left + b.right + 1) / width,
        .y_percent = 50 * (b.top + b.bottom + 1) / height,
        .box = {
            .left = PLATE_COORD_SCALE * b.left / width,
            .top = PLATE_COORD_SCALE * b.top / height,
            .right = PLATE_COORD_SCALE * (b.right + 1) / width,
            .bottom = PLATE_COORD_SCALE * (b.bottom + 1) / height,
        },
        .visible_text = "??????",
        .full_layout = true,
    };
    if (white < 85) {
        return true;
    }

    unsigned best = 0;
    for (int dy = -2; dy <= 2; dy += 2) {
        for (int dx = -2; dx <= 2; dx += 2) {
            char text[PLATE_LENGTH + 1] = {0};
            unsigned score = 0, recognized = 0;
            for (unsigned i = 0; i < PLATE_LENGTH; i++) {
                uint8_t pattern[7] = {0};
                for (unsigned y = 0; y < 7; y++) {
                    for (unsigned x = 0; x < 5; x++) {
                        const unsigned luma = cell_luminance(rgb, width, b, 3 + i * 6 + x, 3 + y, dx, dy);
                        if (luma < 55 * white / 100) {
                            pattern[y] |= 1u << (4 - x);
                        }
                    }
                }
                const char glyph = i < 3 ? read_glyph(pattern, 0, 26, &score) :
                                           read_glyph(pattern, 26, 36, &score);
                text[i] = glyph ? glyph : '?';
                recognized += glyph != 0;
            }
            const unsigned quality = 256 * recognized + (256 - score);
            if (quality > best) {
                best = quality;
                memcpy(reading->visible_text, text, sizeof(text));
            } else if (quality == best) {
                for (unsigned i = 0; i < PLATE_LENGTH; i++) {
                    if (reading->visible_text[i] != text[i]) reading->visible_text[i] = '?';
                }
            }
        }
    }
    if (!strchr(reading->visible_text, '?')) {
        strcpy(reading->text, reading->visible_text);
    }
    return true;
}
