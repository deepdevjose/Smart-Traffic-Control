#include "diagnostics.h"
#include <stdio.h>
#include <string.h>

#define RGB565(r, g, b) ((((r) & 0xf8u) << 8) | (((g) & 0xfcu) << 3) | ((b) >> 3))

enum {
    SCREEN_WIDTH = 128,
    BLACK = RGB565(0, 0, 0),
    FRAME = RGB565(112, 112, 112),
    UNLIT_RING = RGB565(82, 82, 82),
    WHITE = RGB565(255, 255, 255),
    MUTED = RGB565(205, 205, 205),
    RED = RGB565(255, 0, 0),
    YELLOW = RGB565(255, 255, 0),
    GREEN = RGB565(0, 255, 0),
};

// Five-bit rows of the 5x7 glyphs used by the traffic display.
static const uint8_t glyphs['Y' - ' ' + 1][7] = {
    ['-' - ' '] = {0,0,0,31,0,0,0},
    ['0' - ' '] = {14,17,19,21,25,17,14},
    ['1' - ' '] = {4,12,4,4,4,4,14},
    ['2' - ' '] = {14,17,1,2,4,8,31},
    ['3' - ' '] = {30,1,1,14,1,1,30},
    ['4' - ' '] = {2,6,10,18,31,2,2},
    ['5' - ' '] = {31,16,16,30,1,1,30},
    ['6' - ' '] = {14,16,16,30,17,17,14},
    ['7' - ' '] = {31,1,2,4,8,8,8},
    ['8' - ' '] = {14,17,17,14,17,17,14},
    ['9' - ' '] = {14,17,17,15,1,1,14},
    ['A' - ' '] = {14,17,17,31,17,17,17},
    ['B' - ' '] = {30,17,17,30,17,17,30},
    ['D' - ' '] = {30,17,17,17,17,17,30},
    ['E' - ' '] = {31,16,16,30,16,16,31},
    ['F' - ' '] = {31,16,16,30,16,16,16},
    ['G' - ' '] = {14,17,16,23,17,17,15},
    ['H' - ' '] = {17,17,17,31,17,17,17},
    ['I' - ' '] = {14,4,4,4,4,4,14},
    ['L' - ' '] = {16,16,16,16,16,16,31},
    ['M' - ' '] = {17,27,21,21,17,17,17},
    ['N' - ' '] = {17,25,21,19,17,17,17},
    ['O' - ' '] = {14,17,17,17,17,17,14},
    ['P' - ' '] = {30,17,17,30,16,16,16},
    ['R' - ' '] = {30,17,17,30,20,18,17},
    ['S' - ' '] = {15,16,16,14,1,1,30},
    ['T' - ' '] = {31,4,4,4,4,4,4},
    ['V' - ' '] = {17,17,17,17,17,10,4},
    ['W' - ' '] = {17,17,17,21,21,21,10},
    ['X' - ' '] = {17,17,10,4,10,17,17},
    ['Y' - ' '] = {17,17,10,4,4,4,4},
};

static const uint16_t light_colors[] = {BLACK, RED, YELLOW, GREEN};

typedef struct {
    light_t ns, ew;
    const char *mode;
    bool priority;
    char timer[12];
    char vehicles[11];
    char simulated[11];
} screen_t;

static void fill_span(uint8_t row[256], unsigned x, unsigned width, uint16_t color)
{
    for (unsigned i = x; i < x + width; i++) {
        row[2 * i] = color >> 8;
        row[2 * i + 1] = color;
    }
}

static unsigned text_width(const char *text, unsigned scale)
{
    return (6 * strlen(text) - 1) * scale;
}

static void text_row(uint8_t row[256], int y, unsigned x, int top, unsigned scale,
                     const char *text, uint16_t color)
{
    const int offset = y - top;
    if (offset < 0 || offset >= (int)(7 * scale)) return;
    for (; *text; text++, x += 6 * scale) {
        if (*text < ' ' || *text > 'Y') continue;
        const uint8_t bits = glyphs[*text - ' '][offset / scale];
        for (unsigned column = 0; column < 5; column++) {
            if (bits & (1u << (4 - column))) {
                fill_span(row, x + column * scale, scale, color);
            }
        }
    }
}

static void disc_row(uint8_t row[256], unsigned x, int dy, int radius, uint16_t color)
{
    if (dy < -radius || dy > radius) return;
    int dx = radius;
    while (dx * dx + dy * dy > radius * radius) dx--;
    fill_span(row, x - dx, 2 * dx + 1, color);
}

static void signal_row(uint8_t row[256], int y, unsigned left, const char *direction,
                       light_t active)
{
    static const char *const names[] = {"OFF", "RED", "YELLOW", "GREEN"};
    const unsigned center = left + 28;
    if (y == 28 || y == 104) {
        fill_span(row, left, 56, FRAME);
    } else {
        fill_span(row, left, 1, FRAME);
        fill_span(row, left + 55, 1, FRAME);
    }
    text_row(row, y, center - text_width(direction, 2) / 2, 33, 2, direction, WHITE);

    if (y >= 48 && y <= 94) {
        for (int light = LIGHT_RED; light <= LIGHT_GREEN; light++) {
            const int dy = y - (56 + (light - LIGHT_RED) * 15);
            if (light == (int)active) {
                disc_row(row, center, dy, 7, light_colors[light]);
            } else {
                disc_row(row, center, dy, 6, UNLIT_RING);
                disc_row(row, center, dy, 4, BLACK);
            }
        }
    }
    const char *phase = names[active];
    text_row(row, y, center - text_width(phase, 1) / 2, 96, 1, phase, WHITE);
}

static void draw_row(int y, uint8_t row[256], const void *ctx)
{
    const screen_t *screen = ctx;
    fill_span(row, 0, SCREEN_WIDTH, BLACK);
    if (y < 24) {
        text_row(row, y, 6, 8, 1, screen->mode, screen->priority ? YELLOW : MUTED);
        const unsigned scale = strlen(screen->timer) <= 3 ? 2 : 1;
        const unsigned timer_left = 122 - text_width(screen->timer, scale);
        if (timer_left >= 84) text_row(row, y, timer_left - 28, 8, 1, "NEXT", MUTED);
        text_row(row, y, timer_left, scale == 2 ? 5 : 8, scale, screen->timer, WHITE);
    } else if (y >= 28 && y <= 104) {
        signal_row(row, y, 4, "N-S", screen->ns);
        signal_row(row, y, 68, "E-W", screen->ew);
    } else if (y >= 108) {
        if (y == 108) fill_span(row, 4, 120, FRAME);
        text_row(row, y, 5, 109, 1, "VEH", MUTED);
        text_row(row, y, 69, 109, 1, "SIM", MUTED);
        text_row(row, y, 5, 119, 1, screen->vehicles, WHITE);
        text_row(row, y, 69, 119, 1, screen->simulated, WHITE);
    }
}

esp_err_t tft_show_traffic(const traffic_t *traffic, unsigned vehicles,
                          unsigned simulated_ew, unsigned remaining_s)
{
    screen_t screen = {
        .ns = traffic_light(traffic, TRAFFIC_NS),
        .ew = traffic_light(traffic, TRAFFIC_EW),
        .mode = traffic->emergency ? "PRIORITY" : traffic->mode == TRAFFIC_FIXED ? "FIXED" : "ADAPTIVE",
        .priority = traffic->emergency,
    };
    snprintf(screen.timer, sizeof(screen.timer), "%uS", remaining_s);
    snprintf(screen.vehicles, sizeof(screen.vehicles), "%u", vehicles);
    snprintf(screen.simulated, sizeof(screen.simulated), "%u", simulated_ew);
    return tft_draw(draw_row, &screen);
}
