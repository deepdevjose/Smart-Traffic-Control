#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    EVIDENCE_TTL_MS = 24 * 60 * 60 * 1000,
    EVIDENCE_MAX_BYTES = 24 * 1024,
    EVIDENCE_FRAME_WINDOW_MS = 500,
    EVIDENCE_FILE_LIMIT = 48,
};

typedef struct {
    uint64_t event_ms;
    uint32_t session;
} evidence_key_t;

typedef struct {
    evidence_key_t key;
    uint64_t utc_ms;
} evidence_snapshot_t;

static inline bool evidence_expired(uint64_t now, uint64_t event_utc_ms)
{
    return event_utc_ms && now >= event_utc_ms && now - event_utc_ms >= EVIDENCE_TTL_MS;
}

static inline bool evidence_visible(uint64_t now, uint64_t event_utc_ms)
{
    return event_utc_ms && now >= event_utc_ms && !evidence_expired(now, event_utc_ms);
}

static inline bool evidence_frame_matches(uint64_t frame_ms, uint64_t event_ms)
{
    const uint64_t distance = frame_ms >= event_ms ? frame_ms - event_ms : event_ms - frame_ms;
    return distance <= EVIDENCE_FRAME_WINDOW_MS;
}

void evidence_start(const char *root, uint32_t session);
void evidence_request(uint64_t event_ms, uint64_t utc_ms, uint32_t red_period);
bool evidence_available(evidence_key_t key);
int evidence_list(evidence_snapshot_t snapshots[EVIDENCE_FILE_LIMIT]);
uint32_t evidence_revision(void);
size_t evidence_read_jpeg(evidence_key_t key, uint8_t buffer[EVIDENCE_MAX_BYTES], int32_t *frame_offset_ms);

#ifdef SMART_TRAFFIC_TEST_EVIDENCE
uint32_t evidence_bench_saved(void);
bool evidence_bench_clear(void);
#endif
