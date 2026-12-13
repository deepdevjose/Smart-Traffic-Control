#include "plate_card.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_GLYPHS = 90, GLYPH_ROWS = 12 };

typedef struct { unsigned left, top, right, bottom; } box_t;

static const struct {
    char symbol;
    uint8_t rows[GLYPH_ROWS];
} reference[] = {
#include "plate_card_glyphs.inc"
};

static bool visited(const plate_card_workspace_t *work, unsigned index)
{
    return work->visited[index / 8] & (1u << (index % 8));
}

static void enqueue(plate_card_workspace_t *work, unsigned index, unsigned *tail)
{
    work->visited[index / 8] |= 1u << (index % 8);
    work->queue[(*tail)++] = index;
}

static unsigned width_of(box_t box) { return box.right - box.left + 1; }
static unsigned height_of(box_t box) { return box.bottom - box.top + 1; }

static unsigned prepare_luma(const uint8_t *rgb, unsigned pixels, uint8_t *luma)
{
    unsigned histogram[16] = {0};
    for (unsigned i = 0; i < pixels; i++) {
        const uint8_t *p = rgb + 3 * i;
        luma[i] = (77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8;
        histogram[luma[i] >> 4]++;
    }
    unsigned accumulated = 0;
    int bright = 15;
    for (; bright > 0; bright--) {
        accumulated += histogram[bright];
        if (accumulated >= pixels / 8) break;
    }
    const unsigned ink = 3 * (16 * bright + 8) / 5;
    if (ink < 54) return 54;
    return ink > 112 ? 112 : ink;
}

static unsigned collect_ink(unsigned width, unsigned height, unsigned ink,
                            plate_card_workspace_t *work, box_t boxes[MAX_GLYPHS])
{
    const unsigned pixels = width * height;
    memset(work->visited, 0, (pixels + 7) / 8);

    unsigned count = 0;
    for (unsigned i = 0; i < pixels; i++) {
        if (work->luma[i] > ink || visited(work, i)) {
            continue;
        }
        const unsigned x0 = i % width, y0 = i / width;
        box_t box = {x0, y0, x0, y0};
        unsigned tail = 0;
        enqueue(work, i, &tail);
        for (unsigned head = 0; head < tail; head++) {
            const unsigned pos = work->queue[head];
            const int x = pos % width, y = pos / width;
            if ((unsigned)x < box.left) box.left = x;
            if ((unsigned)x > box.right) box.right = x;
            if ((unsigned)y < box.top) box.top = y;
            if ((unsigned)y > box.bottom) box.bottom = y;
            for (int yy = y > 0 ? y - 1 : y; yy <= y + 1 && yy < (int)height; yy++) {
                for (int xx = x > 0 ? x - 1 : x; xx <= x + 1 && xx < (int)width; xx++) {
                    const unsigned adjacent = yy * width + xx;
                    if (work->luma[adjacent] <= ink && !visited(work, adjacent)) {
                        enqueue(work, adjacent, &tail);
                    }
                }
            }
        }
        const unsigned w = width_of(box), h = height_of(box);
        if (h < 7 || h > height / 3 || w < 2 || 5 * w > 6 * h || tail < h ||
            100 * tail > 80 * w * h || !box.left || !box.top ||
            box.right + 1 == width || box.bottom + 1 == height) {
            continue;
        }
        if (count == MAX_GLYPHS) {
            return count;
        }
        boxes[count++] = box;
    }
    return count;
}

static bool paper_behind(const uint8_t *luma, unsigned width, unsigned height, box_t box, unsigned paper)
{
    const unsigned margin = height_of(box) / 6 + 1;
    if (box.top < margin || box.bottom + margin >= height || width_of(box) * 7 < width) {
        return false;
    }
    unsigned samples = 0;
    for (unsigned i = 0; i < 6; i++) {
        const unsigned x = box.left + (2 * i + 1) * width_of(box) / 12;
        samples += luma[(box.top - margin) * width + x] >= paper;
        samples += luma[(box.bottom + margin) * width + x] >= paper;
    }
    return samples >= 10;
}

static char classify(const uint8_t *luma, unsigned width, box_t box, const char *alphabet, unsigned ink)
{
    uint8_t rows[GLYPH_ROWS] = {0};
    const unsigned w = width_of(box), h = height_of(box);
    for (unsigned y = 0; y < GLYPH_ROWS; y++) {
        for (unsigned x = 0; x < 8; x++) {
            const unsigned px = box.left + (2 * x + 1) * w / 16;
            const unsigned py = box.top + (2 * y + 1) * h / (2 * GLYPH_ROWS);
            if (luma[py * width + px] <= ink) {
                rows[y] |= 1u << x;
            }
        }
    }

    unsigned best = UINT_MAX, second = UINT_MAX;
    char letter = 0;
    for (unsigned i = 0; i < sizeof(reference) / sizeof(reference[0]); i++) {
        const char test = reference[i].symbol;
        if (alphabet && !strchr(alphabet, test)) continue;
        unsigned distance = 0;
        for (unsigned y = 0; y < GLYPH_ROWS; y++) {
            distance += __builtin_popcount((unsigned)(reference[i].rows[y] ^ rows[y]));
        }
        if (3 * w < h && test != '1' && test != 'I' && test != 'J') {
            distance += 12;
        }
        if (distance < best) {
            if (test != letter) second = best;
            best = distance;
            letter = test;
        } else if (test != letter && distance < second) {
            second = distance;
        }
    }
    return best <= 30 && second >= best + 4 ? letter : '\0';
}

bool plate_card_read(const uint8_t *rgb, unsigned width, unsigned height,
                     plate_card_workspace_t *work, plate_reading_t *reading)
{
    if (!work || !width || height > CARD_IMAGE_CAPACITY / width) {
        return false;
    }

    box_t boxes[MAX_GLYPHS], selected[PLATE_LENGTH];
    const unsigned ink = prepare_luma(rgb, width * height, work->luma);
    const unsigned count = collect_ink(width, height, ink, work, boxes);
    unsigned best = UINT_MAX;
    unsigned best_count = 0;
    box_t area = {0};
    for (unsigned i = 0; i < count; i++) {
        box_t line[PLATE_LENGTH] = {boxes[i]};
        box_t group = boxes[i];
        unsigned loss = 0, ch;
        const unsigned base_height = height_of(group);
        for (ch = 1; ch < PLATE_LENGTH; ch++) {
            box_t prev = line[ch - 1];
            unsigned found = count, cost = UINT_MAX;
            for (unsigned j = 0; j < count; j++) {
                const box_t b = boxes[j];
                const unsigned h = height_of(b);
                if (b.left <= prev.right || 5 * h < 3 * base_height || 5 * h > 8 * base_height) continue;
                const unsigned gap = b.left - prev.right - 1;
                const unsigned dy = abs((int)b.bottom - (int)boxes[i].bottom);
                if (gap > base_height || 3 * dy > base_height + 3) continue;
                const unsigned diff = abs((int)h - (int)base_height);
                const unsigned penalty = 2 * gap + 3 * dy + diff;
                if (penalty < cost) {
                    cost = penalty;
                    found = j;
                }
            }
            if (found == count) break;
            line[ch] = boxes[found];
            loss += cost;
            group.right = line[ch].right;
            if (line[ch].top < group.top) group.top = line[ch].top;
            if (line[ch].bottom > group.bottom) group.bottom = line[ch].bottom;
        }
        if (ch >= 4 && (ch > best_count || (ch == best_count && loss < best)) &&
            paper_behind(work->luma, width, height, group, ink + 16)) {
            best = loss;
            best_count = ch;
            area = group;
            memcpy(selected, line, sizeof(selected));
        }
    }
    if (!best_count) {
        return false;
    }

    *reading = (plate_reading_t){
        .x_percent = 50 * (area.left + area.right + 1) / width,
        .y_percent = 50 * (area.top + area.bottom + 1) / height,
        .box = {
            .left = PLATE_COORD_SCALE * area.left / width,
            .top = PLATE_COORD_SCALE * area.top / height,
            .right = PLATE_COORD_SCALE * (area.right + 1) / width,
            .bottom = PLATE_COORD_SCALE * (area.bottom + 1) / height,
        },
        .full_layout = best_count == PLATE_LENGTH,
    };
    unsigned recognized = 0;
    for (unsigned i = 0; i < best_count; i++) {
        const char *alphabet = NULL;
        if (reading->full_layout) {
            alphabet = i < 3 ? "ABCDEFGHIJKLMNOPQRSTUVWXYZ" : "0123456789";
        }
        const char glyph = classify(work->luma, width, selected[i], alphabet, ink);
        reading->visible_text[i] = glyph ? glyph : '?';
        recognized += glyph != '\0';
    }
    if (recognized == PLATE_LENGTH) {
        memcpy(reading->text, reading->visible_text, sizeof(reading->text));
    }
    return reading->full_layout || recognized >= 2;
}
