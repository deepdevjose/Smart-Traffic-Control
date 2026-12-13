#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "traffic.h"

enum {
    ANALYTICS_BINS = 7 * 24 * 4,
    ANALYTICS_BIN_MS = 900000,
    ANALYTICS_ALL = 2,
    ANALYTICS_ON_RED = 1,
    ANALYTICS_HIGH_DEMAND = 2,
    ANALYTICS_SIGNAL_UNKNOWN = 4,
    ANALYTICS_HIGH_DEMAND_MIN = 3,
};

typedef enum {
    EVENT_SESSION = 1, EVENT_CLOCK, EVENT_VEHICLE, EVENT_CROSSING, EVENT_SIMULATED,
    EVENT_TRANSITION, EVENT_EMERGENCY, EVENT_PRIORITY_GREEN, EVENT_ULTRASONIC, EVENT_CAMERA,
    EVENT_UVC_ERROR, EVENT_UVC_RECOVERY,
} analytics_kind_t;

typedef struct {
    uint64_t utc_ms, uptime_ms;
    uint32_t id, session, value, auxiliary, demand_ns, demand_ew, red_period;
    uint8_t kind, approach, signal, mode;
    uint8_t flags, phase;
    uint16_t reserved;
} analytics_event_t;

static inline bool analytics_signal_covered(const analytics_event_t *event)
{
    return !(event->flags & ANALYTICS_SIGNAL_UNKNOWN) && event->signal != LIGHT_OFF &&
        (event->signal != LIGHT_RED || event->red_period);
}

typedef struct {
    uint32_t slot, vehicles, crossings, simulated_ns, simulated_ew, samples, covered;
} analytics_bin_t;

typedef struct {
    uint64_t green_ms[2], load_green_ms[2], priority_ms;
    uint32_t vehicles, covered, crossings, simulated[2], transitions, greens[2];
    uint32_t emergency[4], load_greens[2], priorities, priority_max_ms, pending_ns, pending_ew;
} analytics_mode_t;

typedef struct {
    analytics_mode_t modes[2];
    uint64_t valid_echoes, missing_echoes, frames_received, frames_processed, decode_errors;
    uint32_t camera_errors, recoveries, untimed_vehicles, untimed_crossings;
    uint32_t last_id, latest_slot;
} analytics_summary_t;

typedef struct {
    esp_err_t error;
    uint32_t session, first_id, last_id, pending, dropped;
    bool clock_synced;
    analytics_summary_t summary;
} analytics_status_t;

void analytics_start(traffic_mode_t mode);
void analytics_emit(analytics_event_t event);
bool analytics_sync_clock(uint64_t utc_ms);
uint64_t analytics_utc_at(uint64_t uptime_ms);
analytics_status_t analytics_status(void);
unsigned analytics_read_events(uint32_t first, analytics_event_t *events, unsigned capacity);
analytics_bin_t analytics_read_bin(uint32_t slot);
