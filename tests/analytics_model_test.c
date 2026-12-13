#include "analytics_model.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    static analytics_model_t model;
    analytics_event_t event = {
        .id = 1, .kind = EVENT_VEHICLE, .mode = TRAFFIC_SMART,
        .approach = TRAFFIC_NS, .signal = LIGHT_RED, .red_period = 4,
        .utc_ms = UINT64_C(1797163200000),
    };
    const uint32_t slot = event.utc_ms / ANALYTICS_BIN_MS;
    analytics_accumulate(&model, &event);
    analytics_accumulate(&model, &event); // Replaying the checkpoint tail is idempotent.
    assert(model.summary.modes[TRAFFIC_SMART].vehicles == 1);
    assert(model.summary.modes[TRAFFIC_SMART].covered == 1);
    event.kind = EVENT_CROSSING;
    event.id++;
    analytics_accumulate(&model, &event);
    assert(model.bins[slot % ANALYTICS_BINS].vehicles == 1);
    assert(model.bins[slot % ANALYTICS_BINS].crossings == 1);

    event.id++;
    event.kind = EVENT_SIMULATED;
    event.approach = TRAFFIC_EW;
    event.value = 8;
    analytics_accumulate(&model, &event);
    assert(model.bins[slot % ANALYTICS_BINS].simulated_ew == 8);
    assert(model.bins[slot % ANALYTICS_BINS].vehicles == 1);

    event.id++;
    event.kind = EVENT_TRANSITION;
    event.flags = ANALYTICS_HIGH_DEMAND;
    event.auxiliary = 1;
    event.value = 15000;
    analytics_accumulate(&model, &event);
    assert(model.summary.modes[TRAFFIC_SMART].load_greens[1] == 1);
    assert(model.summary.modes[TRAFFIC_SMART].green_ms[TRAFFIC_EW] == 15000);

    event.id++;
    event.kind = EVENT_VEHICLE;
    event.mode = TRAFFIC_FIXED;
    event.approach = TRAFFIC_NS;
    event.flags = ANALYTICS_SIGNAL_UNKNOWN;
    event.utc_ms = 0;
    analytics_accumulate(&model, &event);
    assert(model.summary.untimed_vehicles == 1);
    assert(model.summary.modes[TRAFFIC_FIXED].vehicles == 1);
    assert(model.summary.modes[TRAFFIC_FIXED].covered == 0);
    event.flags = 0;
    assert(model.bins[slot % ANALYTICS_BINS].vehicles == 1);

    event.id++;
    event.utc_ms = (uint64_t)(slot + ANALYTICS_BINS) * ANALYTICS_BIN_MS;
    analytics_accumulate(&model, &event);
    assert(model.bins[slot % ANALYTICS_BINS].crossings == 0);
    event.id++;
    event.kind = EVENT_CROSSING;
    event.utc_ms = (uint64_t)slot * ANALYTICS_BIN_MS;
    analytics_accumulate(&model, &event);
    assert(model.bins[slot % ANALYTICS_BINS].crossings == 0);
    assert(model.bins[slot % ANALYTICS_BINS].slot == slot + ANALYTICS_BINS);
    puts("Analytics aggregation checks passed");
}
