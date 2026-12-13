#include "diagnostics.h"
#include <stdio.h>
#include <string.h>

enum { ROWS = 6, COLUMNS = 10, SCALE = 2, ROW_HEIGHT = 21 };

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

typedef struct {
    char line[ROWS][COLUMNS + 1];
    uint16_t color[ROWS];
} screen_t;

static void draw_row(int y, uint8_t row[256], const void *ctx)
{
    const screen_t *screen = ctx;
    memset(row, 0, 256);
    const int line = y / ROW_HEIGHT;
    const int offset = y % ROW_HEIGHT - 3;
    if (line >= ROWS || offset < 0 || offset >= 7 * SCALE) {
        return;
    }
    for (unsigned i = 0; screen->line[line][i]; i++) {
        const char symbol = screen->line[line][i];
        if (symbol < ' ' || symbol > 'Y') {
            continue;
        }
        const uint8_t bits = glyphs[symbol - ' '][offset / SCALE];
        for (unsigned pixel = 0; pixel < 5 * SCALE; pixel++) {
            if (bits & (1u << (4 - pixel / SCALE))) {
                const unsigned x = 4 + i * 6 * SCALE + pixel;
                row[x * 2] = screen->color[line] >> 8;
                row[x * 2 + 1] = screen->color[line];
            }
        }
    }
}

esp_err_t tft_show_traffic(const traffic_t *traffic, unsigned vehicles,
                           unsigned simulated_ew, unsigned remaining_s)
{
    static const char *const names[] = {"", "RED", "YELLOW", "GREEN"};
    static const uint16_t colors[] = {0, 0xf986, 0xff02, 0x47eb};
    screen_t screen = { .color = {0x7e9f, 0, 0, 0xffff, 0xffff, 0xff02} };

    const light_t ns = traffic_light(traffic, TRAFFIC_NS);
    const light_t ew = traffic_light(traffic, TRAFFIC_EW);
    screen.color[1] = colors[ns];
    screen.color[2] = colors[ew];
    snprintf(screen.line[0], sizeof(screen.line[0]), "%s %uS",
             traffic->mode == TRAFFIC_FIXED ? "FIXED" : "SMART", remaining_s);
    snprintf(screen.line[1], sizeof(screen.line[1]), "N-S %s", names[ns]);
    snprintf(screen.line[2], sizeof(screen.line[2]), "E-W %s", names[ew]);
    snprintf(screen.line[3], sizeof(screen.line[3]), "VEH %u", vehicles);
    snprintf(screen.line[4], sizeof(screen.line[4]), "SIM %u", simulated_ew);
    if (traffic->emergency) {
        snprintf(screen.line[5], sizeof(screen.line[5]), "PRIORITY");
    }
    return tft_draw(draw_row, &screen);
}
