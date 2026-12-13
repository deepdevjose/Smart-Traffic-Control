#include "analytics_web.h"
#include "traffic_analytics.h"
#include "violation_evidence.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"

extern const char analytics_js_start[] asm("_binary_analytics_js_start");
extern const char analytics_js_end[] asm("_binary_analytics_js_end");

static const char *const kinds[] = {
    "unknown", "session", "clock_sync", "vehicle_detected", "red_light_crossing", "simulated_demand",
    "phase_transition", "emergency_requested", "priority_green", "ultrasonic_sample", "camera_sample",
    "uvc_error", "uvc_recovery",
};
static const char *const approaches[] = {"north_south", "east_west", "all"};
static const char *const signals[] = {"off", "red", "yellow", "green"};
static const char *const modes[] = {"adaptive", "fixed", "bench"};
static const char *const phases[] = {"all_red", "green", "yellow"};

static const char *source(unsigned kind)
{
    switch (kind) {
    case EVENT_VEHICLE:
    case EVENT_CROSSING:
    case EVENT_ULTRASONIC: return "hc_sr04";
    case EVENT_SIMULATED:
    case EVENT_EMERGENCY: return "button";
    case EVENT_CAMERA:
    case EVENT_UVC_ERROR:
    case EVENT_UVC_RECOVERY: return "uvc";
    case EVENT_CLOCK: return "browser";
    default: return "controller";
    }
}

static const char *lookup(const char *const *names, unsigned count, unsigned index)
{
    return index < count ? names[index] : "unknown";
}

#define LABEL(names, key) lookup(names, sizeof(names) / sizeof(names[0]), key)

static esp_err_t send_meta(httpd_req_t *request, const analytics_status_t *status)
{
    const analytics_summary_t *sum = &status->summary;
    char line[700];
    snprintf(line, sizeof(line),
        "{\"storage\":\"%s\",\"session\":%" PRIu32 ",\"first_id\":%" PRIu32 ",\"last_id\":%" PRIu32
        ",\"pending\":%" PRIu32 ",\"dropped\":%" PRIu32 ",\"clock_synced\":%s,\"latest_slot\":%" PRIu32
        ",\"untimed_vehicles\":%" PRIu32 ",\"untimed_crossings\":%" PRIu32 ",\"evidence_revision\":%" PRIu32
        ",\"reliability\":{\"valid_echoes\":%" PRIu64 ",\"missing_echoes\":%" PRIu64
        ",\"frames_received\":%" PRIu64 ",\"frames_processed\":%" PRIu64 ",\"decode_errors\":%" PRIu64
        ",\"camera_errors\":%" PRIu32 ",\"recoveries\":%" PRIu32 "},\"modes\":[",
        esp_err_to_name(status->error), status->session, status->first_id, status->last_id,
        status->pending, status->dropped, status->clock_synced ? "true" : "false", sum->latest_slot,
        sum->untimed_vehicles, sum->untimed_crossings, evidence_revision(), sum->valid_echoes, sum->missing_echoes,
        sum->frames_received, sum->frames_processed, sum->decode_errors, sum->camera_errors, sum->recoveries);
    esp_err_t err = httpd_resp_sendstr_chunk(request, line);
    for (unsigned i = 0; i < 2 && err == ESP_OK; i++) {
        const analytics_mode_t *m = &sum->modes[i];
        snprintf(line, sizeof(line),
            "%s{\"mode\":\"%s\",\"vehicles\":%" PRIu32 ",\"covered\":%" PRIu32 ",\"crossings\":%" PRIu32
            ",\"simulated\":[%" PRIu32 ",%" PRIu32 "],\"transitions\":%" PRIu32
            ",\"greens\":[%" PRIu32 ",%" PRIu32 "],\"green_ms\":[%" PRIu64 ",%" PRIu64
            "],\"load_greens\":[%" PRIu32 ",%" PRIu32 "],\"load_green_ms\":[%" PRIu64 ",%" PRIu64
            "],\"pending\":[%" PRIu32 ",%" PRIu32 "],\"emergency\":[%" PRIu32 ",%" PRIu32
            ",%" PRIu32 ",%" PRIu32 "],\"priorities\":%" PRIu32 ",\"priority_ms\":%" PRIu64
            ",\"priority_max_ms\":%" PRIu32 "}",
            i ? "," : "", modes[i], m->vehicles, m->covered, m->crossings, m->simulated[0], m->simulated[1],
            m->transitions, m->greens[0], m->greens[1], m->green_ms[0], m->green_ms[1],
            m->load_greens[0], m->load_greens[1], m->load_green_ms[0], m->load_green_ms[1],
            m->pending_ns, m->pending_ew, m->emergency[0], m->emergency[1], m->emergency[2],
            m->emergency[3], m->priorities, m->priority_ms, m->priority_max_ms);
        err = httpd_resp_sendstr_chunk(request, line);
    }
    return err == ESP_OK ? httpd_resp_sendstr_chunk(request, "]}") : err;
}

static esp_err_t send_bins(httpd_req_t *request, const analytics_status_t *status)
{
    esp_err_t err = httpd_resp_sendstr_chunk(request, "[");
    const uint32_t latest = status->summary.latest_slot;
    const uint32_t first = latest >= ANALYTICS_BINS ? latest - ANALYTICS_BINS + 1 : 1;
    bool comma = false;
    for (uint32_t slot = first; slot <= latest && err == ESP_OK; slot++) {
        const analytics_bin_t bin = analytics_read_bin(slot);
        if (!bin.slot) continue;
        char line[120];
        snprintf(line, sizeof(line), "%s[%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32
            ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 "]", comma ? "," : "", slot, bin.vehicles, bin.crossings,
            bin.simulated_ns, bin.simulated_ew, bin.samples, bin.covered);
        comma = true;
        err = httpd_resp_sendstr_chunk(request, line);
    }
    return err == ESP_OK ? httpd_resp_sendstr_chunk(request, "]") : err;
}

static int event_line(char *line, size_t size, const analytics_event_t *event, bool csv, bool comma)
{
    const char *type = LABEL(kinds, event->kind), *approach = LABEL(approaches, event->approach);
    const char *signal = LABEL(signals, event->signal), *mode = LABEL(modes, event->mode);
    const char *phase = LABEL(phases, event->phase);
    const bool vehicle = event->kind == EVENT_VEHICLE || event->kind == EVENT_CROSSING;
    const char *covered = vehicle ? (analytics_signal_covered(event) ? "true" : "false") : NULL;
    const bool photo = event->kind == EVENT_CROSSING &&
        evidence_available((evidence_key_t){.session = event->session, .event_ms = event->uptime_ms});
    char photo_url[60] = {0};
    if (photo) snprintf(photo_url, sizeof(photo_url), "/api/analytics?view=evidence&id=%" PRIu32, event->id);
    char timestamp[24] = "null";
    if (event->utc_ms) snprintf(timestamp, sizeof(timestamp), "%" PRIu64, event->utc_ms);
    else if (csv) timestamp[0] = '\0';
    if (csv) {
        return snprintf(line, size, "%" PRIu32 ",%s,%" PRIu32 ",%s,%" PRIu64 ",%s,%s,%s,%s,%s,%" PRIu32
            ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%s,%s,%s\r\n",
            event->id, type, event->session, timestamp, event->uptime_ms, approach, source(event->kind), mode,
            signal, phase, event->red_period, event->value, event->auxiliary, event->demand_ns,
            event->demand_ew, covered ? covered : "", photo ? "true" : "false", photo_url);
    }
    return snprintf(line, size,
        "%s{\"event_id\":%" PRIu32 ",\"event_type\":\"%s\",\"session\":%" PRIu32
        ",\"timestamp_utc\":%s,\"uptime_ms\":%" PRIu64 ",\"approach\":\"%s\",\"source\":\"%s\""
        ",\"traffic_mode\":\"%s\",\"signal_state\":\"%s\",\"phase\":\"%s\",\"red_period_id\":%" PRIu32
        ",\"value\":%" PRIu32 ",\"auxiliary\":%" PRIu32 ",\"demand_ns\":%" PRIu32 ",\"demand_ew\":%" PRIu32
        ",\"signal_covered\":%s,\"evidence_available\":%s,\"evidence_ref\":%s%s%s}",
        comma ? "," : "", event->id, type, event->session, timestamp, event->uptime_ms, approach,
        source(event->kind), mode, signal, phase, event->red_period, event->value, event->auxiliary,
        event->demand_ns, event->demand_ew, covered ? covered : "null", photo ? "true" : "false",
        photo ? "\"" : "", photo ? photo_url : "null", photo ? "\"" : "");
}

static esp_err_t send_events(httpd_req_t *request, const analytics_status_t *status, bool csv)
{
    static const char header[] = "event_id,event_type,session,timestamp_utc_ms,uptime_ms,approach,source,"
        "traffic_mode,signal_state,phase,red_period_id,value,auxiliary,demand_ns,demand_ew,signal_covered,evidence_available,evidence_ref\r\n";
    uint32_t first = status->first_id;
    if (!csv && status->last_id >= 30 && first <= status->last_id - 30) first = status->last_id - 29;
    esp_err_t err = httpd_resp_sendstr_chunk(request, csv ? header : "[");
    bool comma = false;
    analytics_event_t *events = malloc(32 * sizeof(*events));
    char *lines = malloc(2048);
    if (!events || !lines) err = ESP_ERR_NO_MEM;
    while (first && first <= status->last_id && err == ESP_OK) {
        unsigned count = analytics_read_events(first, events, 32);
        if (!count) {
            const uint32_t retained = analytics_status().first_id;
            if (retained <= first || !csv) break;
            first = retained;
            continue;
        }
        unsigned used = 0;
        for (unsigned i = 0; i < count && events[i].id <= status->last_id; i++) {
            if (used > 1200) {
                err = httpd_resp_send_chunk(request, lines, used);
                if (err != ESP_OK) break;
                used = 0;
            }
            used += event_line(lines + used, 2048 - used, &events[i], csv, comma);
            comma = true;
        }
        if (used && err == ESP_OK) err = httpd_resp_send_chunk(request, lines, used);
        first += count;
        if (csv) vTaskDelay(1);
    }
    free(events);
    free(lines);
    return err == ESP_OK && !csv ? httpd_resp_sendstr_chunk(request, "]") : err;
}

static esp_err_t send_snapshots(httpd_req_t *request)
{
    evidence_snapshot_t *snapshots = malloc(EVIDENCE_FILE_LIMIT * sizeof(*snapshots));
    if (!snapshots) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Evidence list unavailable");
    }
    const int count = evidence_list(snapshots);
    if (count < 0) {
        free(snapshots);
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Evidence list temporarily unavailable");
    }
    esp_err_t err = httpd_resp_sendstr_chunk(request, "[");
    for (int i = 0; i < count && err == ESP_OK; i++) {
        const evidence_snapshot_t *photo = &snapshots[i];
        char line[168];
        snprintf(line, sizeof(line),
                 "%s{\"timestamp_utc\":%" PRIu64 ",\"evidence_ref\":\"/api/analytics?view=evidence&session=%" PRIu32
                 "&time=%" PRIu64 "\"}", i ? "," : "", photo->utc_ms, photo->key.session, photo->key.event_ms);
        err = httpd_resp_sendstr_chunk(request, line);
    }
    free(snapshots);
    if (err == ESP_OK) err = httpd_resp_sendstr_chunk(request, "]");
    return err == ESP_OK ? httpd_resp_send_chunk(request, NULL, 0) : err;
}

static bool read_number(const char *query, const char *name, uint64_t *value)
{
    char digits[21];
    if (httpd_query_key_value(query, name, digits, sizeof(digits)) != ESP_OK ||
        !digits[0] || strspn(digits, "0123456789") != strlen(digits)) return false;
    errno = 0;
    *value = strtoull(digits, NULL, 10);
    return errno == 0;
}

static esp_err_t send_evidence(httpd_req_t *request, const char *query)
{
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    evidence_key_t key;
    uint64_t id, session, time;
    if (read_number(query, "id", &id)) {
        analytics_event_t event;
        if (!id || id > UINT32_MAX || analytics_read_events(id, &event, 1) != 1 || event.kind != EVENT_CROSSING) {
            return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Snapshot unavailable");
        }
        key = (evidence_key_t){.session = event.session, .event_ms = event.uptime_ms};
    } else if (read_number(query, "session", &session) && session && session <= UINT32_MAX &&
               read_number(query, "time", &time)) {
        key = (evidence_key_t){.session = session, .event_ms = time};
    } else {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid evidence reference");
    }
    if (!evidence_available(key)) {
        return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Snapshot unavailable or expired");
    }
    uint8_t *image = heap_caps_malloc(EVIDENCE_MAX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!image) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Image buffer unavailable");
    int32_t offset;
    const size_t size = evidence_read_jpeg(key, image, &offset);
    esp_err_t err;
    if (size) {
        char frame_offset[20];
        snprintf(frame_offset, sizeof(frame_offset), "%" PRId32, offset);
        httpd_resp_set_type(request, "image/jpeg");
        httpd_resp_set_hdr(request, "X-Frame-Offset-Ms", frame_offset);
        err = httpd_resp_send(request, (const char *)image, size);
    } else {
        err = httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "Snapshot unavailable or expired");
    }
    free(image);
    return err;
}

static esp_err_t show_analytics(httpd_req_t *request)
{
    char query[72], view[12] = {0};
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "view", view, sizeof(view));
    }
    if (!strcmp(view, "evidence")) return send_evidence(request, query);
    const bool csv = !strcmp(view, "csv");
    httpd_resp_set_type(request, csv ? "text/csv; charset=utf-8" : "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    if (!strcmp(view, "snapshots")) return send_snapshots(request);
    if (csv) httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=traffic-events.csv");
    const analytics_status_t status = analytics_status();
    esp_err_t err;
    if (!strcmp(view, "bins")) err = send_bins(request, &status);
    else if (csv || !strcmp(view, "events")) err = send_events(request, &status, csv);
    else err = send_meta(request, &status);
    return err == ESP_OK ? httpd_resp_send_chunk(request, NULL, 0) : err;
}

static esp_err_t set_time(httpd_req_t *request)
{
    char value[16];
    if (request->content_len || httpd_req_get_hdr_value_str(request, "X-Traffic-UTC", value, sizeof(value)) != ESP_OK ||
        strlen(value) != 13 || strspn(value, "0123456789") != 13 ||
        !analytics_sync_clock(strtoull(value, NULL, 10))) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected a UTC timestamp in milliseconds");
    }
    return httpd_resp_sendstr(request, "Clock synchronized");
}

static esp_err_t send_script(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/javascript; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, analytics_js_start, analytics_js_end - analytics_js_start);
}

esp_err_t analytics_web_register(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        {.uri = "/api/analytics", .method = HTTP_GET, .handler = show_analytics},
        {.uri = "/api/analytics/time", .method = HTTP_POST, .handler = set_time},
        {.uri = "/analytics.js", .method = HTTP_GET, .handler = send_script},
    };
    for (unsigned i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        const esp_err_t error = httpd_register_uri_handler(server, &routes[i]);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}
