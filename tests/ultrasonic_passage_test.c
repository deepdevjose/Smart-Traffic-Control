#include "ultrasonic_passage.h"
#include <assert.h>
#include <stdio.h>

static void clear_lane(ultrasonic_passage_t *state, uint64_t first_ms, uint32_t red)
{
    assert(ultrasonic_passage_sample(state, 1600, first_ms, red) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(state, -1, first_ms + 60, red) == NO_PASSAGE);
    assert(state->present);
    assert(ultrasonic_passage_sample(state, 1600, first_ms + 120, red) == NO_PASSAGE);
    assert(!state->present);
}

int main(void)
{
    ultrasonic_passage_t state = {0};
    assert(ultrasonic_passage_sample(&state, 1000, 100, 0) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, 1000, 160, 0) == VEHICLE_PASSAGE);
    assert(state.present && state.detections == 1);
    assert(ultrasonic_passage_sample(&state, 900, 220, 1) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, 1300, 280, 1) == NO_PASSAGE);
    assert(state.present && state.detections == 1);
    clear_lane(&state, 340, 1);

    assert(ultrasonic_passage_sample(&state, 1000, 520, 1) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, -1, 580, 1) == NO_PASSAGE);
    assert(!state.present);
    assert(ultrasonic_passage_sample(&state, 1000, 640, 1) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, 1000, 700, 1) == RED_LIGHT_PASSAGE);
    assert(state.present && state.detections == 2 && state.first_near_ms == 640);
    assert(ultrasonic_passage_sample(&state, 1000, 760, 1) == NO_PASSAGE);
    clear_lane(&state, 820, 1);

    for (uint32_t phase = 0; phase <= 2; phase += 2) {
        ultrasonic_passage_t transition = {0};
        assert(ultrasonic_passage_sample(&transition, 1000, 100, 1) == NO_PASSAGE);
        assert(ultrasonic_passage_sample(&transition, 1000, 160, phase) == VEHICLE_PASSAGE);
        assert(transition.present && transition.detections == 1);
    }
    assert(ultrasonic_passage_sample(&state, 1000, 1000, 0) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, 1000, 1060, 2) == VEHICLE_PASSAGE);
    assert(state.present && state.detections == 3);
    clear_lane(&state, 1120, 2);

    assert(ultrasonic_passage_sample(&state, 1100, 1400, 2) == NO_PASSAGE);
    assert(ultrasonic_passage_sample(&state, 1100, 1460, 2) == RED_LIGHT_PASSAGE);
    assert(state.detections == 4 && state.first_near_ms == 1400);
    puts("Ultrasonic red-light passage checks passed");
}
