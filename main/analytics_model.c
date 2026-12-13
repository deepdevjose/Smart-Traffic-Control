#include "analytics_model.h"

void analytics_accumulate(analytics_model_t *model, const analytics_event_t *event)
{
    analytics_summary_t *summary = &model->summary;
    if (event->id <= summary->last_id) return;
    summary->last_id = event->id;
    analytics_bin_t *bin = NULL;
    if (event->utc_ms) {
        const uint32_t slot = event->utc_ms / ANALYTICS_BIN_MS;
        if (slot > summary->latest_slot) summary->latest_slot = slot;
        if (summary->latest_slot - slot < ANALYTICS_BINS) {
            bin = &model->bins[slot % ANALYTICS_BINS];
            if (bin->slot != slot) *bin = (analytics_bin_t){.slot = slot};
        }
    }
    analytics_mode_t *mode = event->mode < TRAFFIC_BENCH ? &summary->modes[event->mode] : NULL;
    switch (event->kind) {
    case EVENT_VEHICLE: {
        const bool covered = analytics_signal_covered(event);
        if (mode) mode->vehicles++;
        if (bin) bin->vehicles++;
        if (mode && covered) mode->covered++;
        if (bin && covered) bin->covered++;
        if (!event->utc_ms) summary->untimed_vehicles++;
        break;
    }
    case EVENT_CROSSING:
        if (mode) mode->crossings++;
        if (bin) bin->crossings++;
        if (!event->utc_ms) summary->untimed_crossings++;
        break;
    case EVENT_SIMULATED:
        if (event->approach < TRAFFIC_DIRECTIONS) {
            if (mode) mode->simulated[event->approach] += event->value;
            if (bin && event->approach == TRAFFIC_NS) bin->simulated_ns += event->value;
            if (bin && event->approach == TRAFFIC_EW) bin->simulated_ew += event->value;
        }
        break;
    case EVENT_TRANSITION:
        if (mode) {
            mode->transitions += event->auxiliary;
            mode->pending_ns = event->demand_ns;
            mode->pending_ew = event->demand_ew;
            if (event->value && event->approach < TRAFFIC_DIRECTIONS) {
                mode->greens[event->approach]++;
                mode->green_ms[event->approach] += event->value;
                const unsigned load = (event->flags & ANALYTICS_HIGH_DEMAND) != 0;
                mode->load_greens[load]++;
                mode->load_green_ms[load] += event->value;
            }
        }
        break;
    case EVENT_EMERGENCY:
        if (mode && event->signal <= LIGHT_GREEN) mode->emergency[event->signal] += event->value;
        break;
    case EVENT_PRIORITY_GREEN:
        if (mode) {
            mode->priorities++;
            mode->priority_ms += event->value;
            if (event->value > mode->priority_max_ms) mode->priority_max_ms = event->value;
        }
        break;
    case EVENT_ULTRASONIC:
        summary->valid_echoes += event->value;
        summary->missing_echoes += event->auxiliary;
        if (bin) bin->samples++;
        break;
    case EVENT_CAMERA:
        summary->frames_received += event->value;
        summary->frames_processed += event->auxiliary;
        summary->decode_errors += event->demand_ns;
        break;
    case EVENT_UVC_ERROR:
        summary->camera_errors++;
        break;
    case EVENT_UVC_RECOVERY:
        summary->recoveries++;
        break;
    }
}
