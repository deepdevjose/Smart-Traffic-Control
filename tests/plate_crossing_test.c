#include "plate.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void sight(plate_tracker_t *tracker, unsigned y, uint64_t ms, uint32_t red)
{
    plate_reading_t reading = {.text = "ABC123", .y_percent = y};
    plate_track(tracker, &reading, ms, red);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i += 2) {
        uint8_t rgb[120 * 80 * 3];
        FILE *image = fopen(argv[i], "rb");
        assert(image && fread(rgb, 1, sizeof(rgb), image) == sizeof(rgb));
        fclose(image);
        plate_reading_t reading = {0};
        bool found = plate_read(rgb, 120, 80, &reading);
        if (!strcmp(argv[i + 1], "-")) {
            assert(!found);
        } else {
            if (!found) fprintf(stderr, "Unreadable plate fixture: %s\n", argv[i]);
            assert(found && !strcmp(reading.text, argv[i + 1]));
        }
    }

    plate_tracker_t red = {0};
    sight(&red, 41, 100, 1);
    sight(&red, 45, 350, 1);
    sight(&red, 49, 600, 1);
    sight(&red, 55, 850, 1);
    assert(!red.log.total);
    sight(&red, 59, 1100, 1);
    sight(&red, 62, 1350, 1);
    assert(red.log.total == 1 && red.log.events[0].time_ms == 850);
    assert(!strcmp(red.log.events[0].text, "ABC123"));

    for (unsigned phase = 0; phase <= 2; phase += 2) {
        plate_tracker_t mixed = {0};
        sight(&mixed, 40, 100, 1);
        sight(&mixed, 45, 350, 1);
        sight(&mixed, 55, 600, phase);
        sight(&mixed, 61, 850, phase);
        assert(!mixed.log.total);
    }
    plate_tracker_t reverse = {0};
    sight(&reverse, 60, 100, 3);
    sight(&reverse, 55, 350, 3);
    sight(&reverse, 45, 600, 3);
    sight(&reverse, 41, 850, 3);
    assert(!reverse.log.total);

    plate_tracker_t stationary = {0};
    sight(&stationary, 42, 100, 3);
    sight(&stationary, 43, 350, 3);
    sight(&stationary, 42, 600, 3);
    assert(!stationary.log.total);

    sight(&red, 40, 3000, 1);
    sight(&red, 44, 3250, 1);
    sight(&red, 55, 3500, 1);
    sight(&red, 58, 3750, 1);
    assert(red.log.total == 2 && red.log.events[1].time_ms == 3500);

    puts("Plate recognition and crossing conditions passed");
}
