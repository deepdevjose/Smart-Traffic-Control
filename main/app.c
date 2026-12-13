#include "diagnostics.h"
#include "traffic_history.h"
#include "traffic_analytics.h"
#include "vision.h"
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
#include "violation_evidence.h"
#endif
#include <fcntl.h>
#include <stdio.h>
#include <stdatomic.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

typedef struct {
    esp_err_t ultrasonic_error, buttons_error, lamps_error, buzzer_error;
    esp_err_t tft_error;
    bool pattern_sent;
    light_t light;
    bool buzzing;
    unsigned lamp_runs, buzzer_runs, tft_runs;
    button_result_t buttons[BUTTON_COUNT];
    traffic_t traffic;
    uint32_t ns_red_period;
} diagnostics_result_t;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static diagnostics_result_t latest;
static QueueHandle_t tests;
static traffic_mode_t boot_mode;
static atomic_int display_error;
static const char *const TAG = "diagnostics";

bool diagnostics_bench_mode(void)
{
    return boot_mode == TRAFFIC_BENCH;
}

bool diagnostics_queue_test(test_id_t test)
{
    return diagnostics_bench_mode() && tests && xQueueSend(tests, &test, 0) == pdTRUE;
}

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}

int diagnostics_json(char *buffer, size_t size)
{
    portENTER_CRITICAL(&lock);
    const diagnostics_result_t result = latest;
    portEXIT_CRITICAL(&lock);

    const ultrasonic_result_t ultrasonic = ultrasonic_result();
    const camera_result_t camera = camera_result();
    char distance[24] = "null";
    if (ultrasonic.echo_us >= 0) {
        const unsigned mm = ((unsigned)ultrasonic.echo_us * 343 + 1000) / 2000;
        snprintf(distance, sizeof(distance), "%u.%u", mm / 10, mm % 10);
    }

    const traffic_t *traffic = &result.traffic;
    const uint64_t now_ms = esp_timer_get_time() / 1000;
    const unsigned remaining_ms = traffic->deadline_ms > now_ms ? traffic->deadline_ms - now_ms : 0;
    static const char *const modes[] = {"smart", "fixed", "bench"};

    return snprintf(buffer, size,
        "{\"uptime_s\":%lu,\"ultrasonic\":{\"error\":\"%s\",\"cm\":%s,"
        "\"present\":%s,\"detections\":%u,\"valid\":%u,\"missing\":%u},"
        "\"buttons\":{\"error\":\"%s\",\"emergency\":{\"pressed\":%s,\"presses\":%u},"
        "\"ns\":{\"pressed\":%s,\"presses\":%u},\"ew\":{\"pressed\":%s,\"presses\":%u}},"
        "\"lamps\":{\"error\":\"%s\",\"phase\":%d,\"runs\":%u},"
        "\"buzzer\":{\"error\":\"%s\",\"on\":%s,\"runs\":%u},"
        "\"tft\":{\"error\":\"%s\",\"pattern\":%s,\"runs\":%u},"
        "\"camera\":{\"phase\":%d,\"error\":\"%s\",\"width\":%u,\"height\":%u,"
        "\"frames\":%u,\"bytes\":%u},"
        "\"traffic\":{\"mode\":\"%s\",\"ns\":%d,\"ew\":%d,\"remaining_ms\":%u,"
        "\"green_ms\":%u,\"pending_ns\":%u,\"pending_ew\":%u,\"priority\":%s,"
        "\"priority_delay_ms\":%u,\"switch_delay_ms\":%u,\"switches\":%u}}",
        (unsigned long)(esp_timer_get_time() / 1000000),
        esp_err_to_name(result.ultrasonic_error), distance, json_bool(ultrasonic.present),
        ultrasonic.detections, ultrasonic.valid, ultrasonic.missing,
        esp_err_to_name(result.buttons_error),
        json_bool(result.buttons[0].pressed), result.buttons[0].presses,
        json_bool(result.buttons[1].pressed), result.buttons[1].presses,
        json_bool(result.buttons[2].pressed), result.buttons[2].presses,
        esp_err_to_name(result.lamps_error), result.light, result.lamp_runs,
        esp_err_to_name(result.buzzer_error), json_bool(result.buzzing), result.buzzer_runs,
        esp_err_to_name(diagnostics_bench_mode() ? result.tft_error : atomic_load(&display_error)), json_bool(result.pattern_sent), result.tft_runs,
        camera.phase, esp_err_to_name(camera.error), camera.width, camera.height,
        camera.frames, camera.bytes, modes[traffic->mode],
        traffic_light(traffic, TRAFFIC_NS), traffic_light(traffic, TRAFFIC_EW), remaining_ms,
        (unsigned)traffic->green_ms, (unsigned)traffic->demand[TRAFFIC_NS],
        (unsigned)traffic->demand[TRAFFIC_EW],
        json_bool(traffic->emergency), (unsigned)traffic->last_priority_delay_ms,
        (unsigned)traffic->max_switch_delay_ms, (unsigned)traffic->switches);
}

static void serial_command(diagnostics_result_t *result)
{
#ifndef SMART_TRAFFIC_TEST_EVIDENCE
    (void)result;
#endif
    char command;
    for (int i = 0; i < 8 && read(STDIN_FILENO, &command, 1) == 1; i++) {
        switch (command) {
        case '?': {
            char json[1536];
            diagnostics_json(json, sizeof(json));
            printf("STATUS %s\n", json);
            break;
        }
        case 'l':
            diagnostics_queue_test(TEST_LAMPS);
            break;
        case 'b':
            diagnostics_queue_test(TEST_BUZZER);
            break;
        case 't':
            diagnostics_queue_test(TEST_TFT);
            break;
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
        case 'r':
            result->traffic.max_switch_delay_ms = 0;
            puts("EVIDENCE_BENCH_RESET");
            break;
        case 'e': {
            const uint64_t event_ms = esp_timer_get_time() / 1000;
            evidence_request(event_ms, analytics_utc_at(event_ms), result->ns_red_period);
            break;
        }
        case 'c':
            if (!evidence_bench_clear()) puts("EVIDENCE_BENCH_CLEAN_ERROR");
            break;
        case 'v':
            printf("EVIDENCE_BENCH %u %u\n", (unsigned)evidence_bench_saved(),
                   (unsigned)result->traffic.max_switch_delay_ms);
            break;
#endif
        }
    }
}

static void display_task(void *ctx)
{
    unsigned previous_second = UINT32_MAX;
    unsigned previous_vehicles = 0, previous_ew = 0;
    uint32_t previous_switches = 0;
    bool previous_priority = false;
    for (;;) {
        portENTER_CRITICAL(&lock);
        const traffic_t traffic = latest.traffic;
        const unsigned ew = latest.buttons[2].presses;
        portEXIT_CRITICAL(&lock);
        const unsigned vehicles = ultrasonic_result().detections;
        const uint64_t now = esp_timer_get_time() / 1000;
        const unsigned remaining = traffic.deadline_ms > now ? (traffic.deadline_ms - now + 999) / 1000 : 0;

        if (traffic.switches != previous_switches || traffic.emergency != previous_priority ||
            remaining != previous_second || vehicles != previous_vehicles || ew != previous_ew) {
            const esp_err_t err = tft_show_traffic(&traffic, vehicles, ew, remaining);
            atomic_store(&display_error, err);
            if (err == ESP_OK) {
                previous_switches = traffic.switches;
                previous_priority = traffic.emergency;
                previous_second = remaining;
                previous_vehicles = vehicles;
                previous_ew = ew;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void bench_step(diagnostics_result_t *result, int64_t now)
{
    static int64_t lamp_started = -3000000;
    static int64_t buzzer_started = -800000;
    static bool tft_attempted;
    static bool tft_available;

    if (!tft_attempted) {
        tft_available = result->tft_error == ESP_OK;
        tft_attempted = true;
    }
    test_id_t test;
    if (xQueueReceive(tests, &test, 0)) {
        switch (test) {
        case TEST_LAMPS:
            if (result->lamps_error == ESP_OK && now - lamp_started >= 3000000) {
                lamp_started = now;
                result->lamp_runs++;
            }
            break;
        case TEST_BUZZER:
            if (result->buzzer_error == ESP_OK && now - buzzer_started >= 800000) {
                buzzer_started = now;
                result->buzzer_runs++;
            }
            break;
        case TEST_TFT:
            if (tft_available) {
                result->tft_error = tft_show_pattern();
                result->pattern_sent = result->tft_error == ESP_OK;
                result->tft_runs++;
            }
            break;
        }
    }
    if (result->lamps_error == ESP_OK) {
        result->light = lamps_test_step(now - lamp_started);
    }
    if (result->buzzer_error == ESP_OK) {
        result->buzzing = buzzer_test_step(now - buzzer_started);
    }
}

static void operate(diagnostics_result_t *result, int64_t now)
{
    static unsigned previous_vehicles, previous_ns, previous_ew, previous_emergency;
    static int64_t buzzer_started = -800000;
    static uint64_t phase_started_ms;
    static bool high_demand_green;
    static bool awaiting_priority_green;
    const unsigned vehicles = ultrasonic_result().detections;
    const unsigned ns = result->buttons[1].presses;
    const unsigned ew = result->buttons[2].presses;
    const unsigned emergency = result->buttons[0].presses;
    const bool request = emergency != previous_emergency;
    const traffic_t before = result->traffic;
    const uint64_t time_ms = now / 1000;

    traffic_step(&result->traffic, time_ms, (vehicles - previous_vehicles) + (ns - previous_ns),
                 ew - previous_ew, request);
    const traffic_t *after = &result->traffic;
    const unsigned simulated[] = {ns - previous_ns, ew - previous_ew};
    for (unsigned direction = 0; direction < TRAFFIC_DIRECTIONS; direction++) {
        if (simulated[direction]) analytics_emit((analytics_event_t){
            .kind = EVENT_SIMULATED, .approach = direction, .uptime_ms = time_ms,
            .signal = traffic_light(&before, direction), .phase = before.phase, .value = simulated[direction],
        });
    }
    if (request) {
        analytics_emit((analytics_event_t){
            .kind = EVENT_EMERGENCY, .approach = TRAFFIC_NS, .uptime_ms = time_ms,
            .signal = traffic_light(&before, TRAFFIC_NS), .phase = before.phase,
            .value = emergency - previous_emergency, .auxiliary = !before.emergency,
        });
        if (!before.emergency) awaiting_priority_green = true;
    }
    if (before.switches != after->switches) {
        const bool ended_green = before.phase == TRAFFIC_GREEN;
        const traffic_direction_t approach = ended_green ? before.direction : after->direction;
        analytics_emit((analytics_event_t){
            .kind = EVENT_TRANSITION, .approach = approach, .uptime_ms = time_ms,
            .signal = traffic_light(after, approach), .phase = after->phase,
            .value = ended_green ? time_ms - phase_started_ms : 0,
            .auxiliary = after->switches - before.switches,
            .demand_ns = after->demand[TRAFFIC_NS], .demand_ew = after->demand[TRAFFIC_EW],
            .flags = ended_green && high_demand_green ? ANALYTICS_HIGH_DEMAND : 0,
        });
        phase_started_ms = time_ms;
        if (after->phase == TRAFFIC_GREEN) {
            const unsigned arrivals = after->direction == TRAFFIC_NS ?
                (vehicles - previous_vehicles) + simulated[TRAFFIC_NS] : simulated[TRAFFIC_EW];
            high_demand_green = before.demand[after->direction] + arrivals >= ANALYTICS_HIGH_DEMAND_MIN;
        }
    }
    if (awaiting_priority_green && after->emergency && traffic_light(after, TRAFFIC_NS) == LIGHT_GREEN) {
        analytics_emit((analytics_event_t){
            .kind = EVENT_PRIORITY_GREEN, .approach = TRAFFIC_NS, .uptime_ms = time_ms,
            .signal = LIGHT_GREEN, .phase = TRAFFIC_GREEN, .value = after->last_priority_delay_ms,
        });
        awaiting_priority_green = false;
    }
    previous_vehicles = vehicles;
    previous_ns = ns;
    previous_ew = ew;
    previous_emergency = emergency;

    if (result->lamps_error == ESP_OK) {
        result->light = traffic_light(&result->traffic, TRAFFIC_NS);
        lamps_set(result->light);
    }
    if (result->buzzer_error == ESP_OK) {
        if (request && now - buzzer_started >= 800000) {
            buzzer_started = now;
            result->buzzer_runs++;
        }
        result->buzzing = buzzer_test_step(now - buzzer_started);
    }
}

north_south_sample_t north_south_sample(void)
{
    portENTER_CRITICAL(&lock);
    const north_south_sample_t sample = {
        .red_period = latest.ns_red_period,
        .signal = latest.lamps_error == ESP_OK ? latest.light : LIGHT_OFF,
        .phase = latest.traffic.phase,
    };
    portEXIT_CRITICAL(&lock);
    return sample;
}

static void traffic_task(void *context)
{
    diagnostics_result_t result = *(const diagnostics_result_t *)context;
    uint32_t red_period_counter = 0;
    const int input_flags = fcntl(STDIN_FILENO, F_GETFL);
    const bool serial_available = input_flags >= 0 &&
        fcntl(STDIN_FILENO, F_SETFL, input_flags | O_NONBLOCK) == 0;
    ESP_LOGI(TAG, "Mode %d, UART 115200: ? status; l, b, t in bench mode", boot_mode);

    for (;;) {
        const int64_t now = esp_timer_get_time();
        if (result.buttons_error == ESP_OK) {
            buttons_sample(now, result.buttons);
        }
        if (diagnostics_bench_mode()) {
            bench_step(&result, now);
        } else {
            operate(&result, now);
            if (result.lamps_error != ESP_OK || result.light != LIGHT_RED) {
                result.ns_red_period = 0;
            } else if (!result.ns_red_period) {
                result.ns_red_period = ++red_period_counter;
            }
        }
        portENTER_CRITICAL(&lock);
        latest = result;
        portEXIT_CRITICAL(&lock);
        if (serial_available) {
            serial_command(&result);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void)
{
    static diagnostics_result_t result;
    result.lamps_error = lamps_init();
    if (result.lamps_error == ESP_OK) {
        lamps_set(LIGHT_RED);
    }
    result.buzzer_error = buzzer_init();
    result.buttons_error = buttons_init();
    if (result.buttons_error == ESP_OK) {
        buttons_sample(esp_timer_get_time(), result.buttons);
    }
    const bool ns_held = result.buttons[1].pressed;
    const bool ew_held = result.buttons[2].pressed;
    boot_mode = ew_held ? (ns_held ? TRAFFIC_BENCH : TRAFFIC_FIXED) : TRAFFIC_SMART;

    const esp_err_t nvs_error = nvs_flash_init();
    if (nvs_error == ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(traffic_history_init());
    } else {
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_error);
    }
    analytics_start(boot_mode);
    result.ultrasonic_error = ultrasonic_init();
    result.tft_error = tft_init();
    atomic_store(&display_error, result.tft_error);

    if (diagnostics_bench_mode()) {
        tests = xQueueCreate(6, sizeof(test_id_t));
        if (!tests) {
            ESP_LOGE(TAG, "Could not create test queue");
            return;
        }
        diagnostics_queue_test(TEST_TFT);
    }
    traffic_init(&result.traffic, boot_mode, esp_timer_get_time() / 1000);
    result.light = LIGHT_RED;
    portENTER_CRITICAL(&lock);
    latest = result;
    portEXIT_CRITICAL(&lock);
    if (!diagnostics_bench_mode() && result.tft_error == ESP_OK &&
        xTaskCreate(display_task, "traffic_tft", 4096, NULL, 3, NULL) != pdPASS) {
        atomic_store(&display_error, ESP_ERR_NO_MEM);
    }

    if (xTaskCreate(traffic_task, "traffic_task", 6144, &result, 6, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Could not start traffic task");
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(vision_start());
    ESP_ERROR_CHECK_WITHOUT_ABORT(camera_init());
    if (nvs_error == ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(web_start());
    }
}
