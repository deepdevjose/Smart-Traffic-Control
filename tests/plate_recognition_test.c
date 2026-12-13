#include "plate.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i += 2) {
        uint8_t rgb[240 * 160 * 3];
        FILE *image = fopen(argv[i], "rb");
        assert(image);
        const size_t size = fread(rgb, 1, sizeof(rgb), image);
        fclose(image);
        assert(size == 120 * 80 * 3 || size == sizeof(rgb));
        const unsigned width = size == sizeof(rgb) ? 240 : 120;
        plate_reading_t reading = {0};
        bool found = plate_read(rgb, width, 2 * width / 3, &reading);
        if (!strcmp(argv[i + 1], "-")) {
            assert(!found);
        } else if (!strcmp(argv[i + 1], "?")) {
            assert(found && !reading.text[0] && reading.box.right > reading.box.left);
        } else {
            if (!found) fprintf(stderr, "Unreadable plate fixture: %s\n", argv[i]);
            assert(found && !strcmp(reading.text, argv[i + 1]));
        }
    }

    puts("Plate recognition checks passed");
}
