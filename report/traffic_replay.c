#include "traffic.h"
#include <assert.h>
#include <stdio.h>

enum { TICK = 10, END = 120000, SERVICE_MS = 1000, CAPACITY = 128 };

static void run(const char *scenario, traffic_mode_t mode, unsigned ns_interval,
                unsigned ew_interval)
{
    traffic_t traffic;
    unsigned arrived[2] = {0}, served[2] = {0};
    unsigned arrival_time[2][CAPACITY];
    uint64_t wait_ms = 0, next_service = 0;
    bool was_green = false;
    traffic_direction_t previous = TRAFFIC_NS;
    traffic_init(&traffic, mode, 0);
    for (unsigned now = 0; now < END; now += TICK) {
        unsigned add[2] = { now % ns_interval == 0, now % ew_interval == 0 };
        for (unsigned lane = 0; lane < 2; ++lane) {
            if (add[lane]) {
                assert(arrived[lane] < CAPACITY);
                arrival_time[lane][arrived[lane]++] = now;
            }
        }
        traffic_step(&traffic, now, add[0], add[1], false);
        assert(traffic_light(&traffic, TRAFFIC_NS) == LIGHT_RED ||
               traffic_light(&traffic, TRAFFIC_EW) == LIGHT_RED);
        const bool green = traffic.phase == TRAFFIC_GREEN;
        const traffic_direction_t lane = traffic.direction;
        if (green && (!was_green || lane != previous)) {
            next_service = now + SERVICE_MS;
        }
        if (green && now >= next_service && served[lane] < arrived[lane]) {
            wait_ms += now - arrival_time[lane][served[lane]++];
            next_service = now + SERVICE_MS;
        }
        was_green = green;
        previous = lane;
    }
    const unsigned done = served[0] + served[1];
    printf("%s,%s,%u,%u,%u,%u,%u,%u,%.2f\n", scenario,
           mode == TRAFFIC_SMART ? "adaptive" : "fixed", arrived[0], arrived[1],
           served[0], served[1], arrived[0] - served[0], arrived[1] - served[1],
           done ? (double)wait_ms / (1000.0 * done) : 0.0);
}
int main(void)
{
    puts("scenario,mode,ns_arrivals,ew_arrivals,ns_served,ew_served,ns_pending,ew_pending,mean_served_delay_s");
    for (unsigned mode = TRAFFIC_SMART; mode <= TRAFFIC_FIXED; ++mode) {
        run("low_balanced", mode, 12000, 12000);
        run("high_ns", mode, 2000, 12000);
    }
}
