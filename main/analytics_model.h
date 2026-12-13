#pragma once

#include "traffic_analytics.h"

typedef struct {
    uint32_t version;
    analytics_summary_t summary;
    analytics_bin_t bins[ANALYTICS_BINS];
} analytics_model_t;

void analytics_accumulate(analytics_model_t *model, const analytics_event_t *event);
