#include "traffic.h"

enum {
    MIN_GREEN_MS = 5000, MAX_GREEN_MS = 15000, PER_ARRIVAL_MS = 2000,
    FIXED_GREEN_MS = 10000, EMERGENCY_GREEN_MS = 10000,
    YELLOW_MS = 2000, CLEARANCE_MS = 1000
};

static void start_green(traffic_t *traffic, uint64_t now)
{
    const uint32_t demand = traffic->demand[traffic->direction];
    const uint32_t limit = (MAX_GREEN_MS - MIN_GREEN_MS) / PER_ARRIVAL_MS;
    traffic->demand[traffic->direction] = 0;
    traffic->green_ms = MIN_GREEN_MS + (demand < limit ? demand : limit) * PER_ARRIVAL_MS;
    if (traffic->mode == TRAFFIC_FIXED) {
        traffic->green_ms = FIXED_GREEN_MS;
    }
    if (traffic->emergency && traffic->direction == TRAFFIC_NS) {
        traffic->green_ms = EMERGENCY_GREEN_MS;
        traffic->last_priority_delay_ms = now - traffic->requested_ms;
    }
    traffic->phase = TRAFFIC_GREEN;
    traffic->deadline_ms = now + traffic->green_ms;
}

static void start_yellow(traffic_t *traffic, uint64_t now)
{
    traffic->phase = TRAFFIC_YELLOW;
    traffic->deadline_ms = now + YELLOW_MS;
    if (traffic->direction == TRAFFIC_NS) {
        traffic->emergency = false;
    }
}

void traffic_init(traffic_t *traffic, traffic_mode_t mode, uint64_t now_ms)
{
    *traffic = (traffic_t){
        .mode = mode, .phase = TRAFFIC_CLEARANCE, .direction = TRAFFIC_NS,
        .deadline_ms = now_ms + CLEARANCE_MS,
    };
}

void traffic_step(traffic_t *traffic, uint64_t now_ms, uint32_t ns_arrivals,
                  uint32_t ew_arrivals, bool priority_request)
{
    traffic->demand[TRAFFIC_NS] += ns_arrivals;
    traffic->demand[TRAFFIC_EW] += ew_arrivals;

    if (priority_request && !traffic->emergency) {
        traffic->emergency = true;
        traffic->requested_ms = now_ms;
        if (traffic->phase == TRAFFIC_GREEN) {
            if (traffic->direction == TRAFFIC_NS) {
                const uint64_t priority_end = now_ms + EMERGENCY_GREEN_MS;
                if (priority_end > traffic->deadline_ms) {
                    traffic->deadline_ms = priority_end;
                }
                traffic->last_priority_delay_ms = 0;
            } else {
                start_yellow(traffic, now_ms);
                traffic->switches++;
            }
        }
    }
    if (now_ms < traffic->deadline_ms) {
        return;
    }
    const uint64_t late = now_ms - traffic->deadline_ms;
    if (late > traffic->max_switch_delay_ms) {
        traffic->max_switch_delay_ms = late > UINT32_MAX ? UINT32_MAX : (uint32_t)late;
    }
    traffic->switches++;
    switch (traffic->phase) {
    case TRAFFIC_GREEN:
        start_yellow(traffic, now_ms);
        break;
    case TRAFFIC_YELLOW:
        traffic->phase = TRAFFIC_CLEARANCE;
        traffic->direction = traffic->direction == TRAFFIC_NS ? TRAFFIC_EW : TRAFFIC_NS;
        traffic->deadline_ms = now_ms + CLEARANCE_MS;
        break;
    case TRAFFIC_CLEARANCE:
        if (traffic->emergency) {
            traffic->direction = TRAFFIC_NS;
        }
        start_green(traffic, now_ms);
        break;
    }
}

light_t traffic_light(const traffic_t *traffic, traffic_direction_t direction)
{
    if (traffic->phase == TRAFFIC_CLEARANCE || traffic->direction != direction) {
        return LIGHT_RED;
    }
    return traffic->phase == TRAFFIC_GREEN ? LIGHT_GREEN : LIGHT_YELLOW;
}
