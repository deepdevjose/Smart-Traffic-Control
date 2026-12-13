#include "ultrasonic_passage.h"

enum {
    ENTER_ECHO_US = 1166, // Approx. 20 cm at 343 m/s.
    EXIT_ECHO_US = 1458,  // Approx. 25 cm, to avoid repeatedly counting at the boundary.
};

ultrasonic_event_t ultrasonic_passage_sample(ultrasonic_passage_t *state, int echo_us,
                                             uint64_t sample_ms, uint32_t ns_red_period)
{
    if (state->present) {
        state->consecutive_far = echo_us < 0 || echo_us >= EXIT_ECHO_US ?
            state->consecutive_far + 1 : 0;
        if (state->consecutive_far >= 3) {
            state->present = false;
            state->near_sample = false;
        }
        return NO_PASSAGE;
    }

    if (echo_us < 0 || echo_us > ENTER_ECHO_US) {
        state->near_sample = false;
        return NO_PASSAGE;
    }
    if (!state->near_sample) {
        state->near_sample = true;
        state->first_near_ms = sample_ms;
        state->first_near_red_period = ns_red_period;
        return NO_PASSAGE;
    }

    state->present = true;
    state->detections++;
    state->consecutive_far = 0;
    if (ns_red_period && state->first_near_red_period == ns_red_period) {
        return RED_LIGHT_PASSAGE;
    }
    return VEHICLE_PASSAGE;
}
