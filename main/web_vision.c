#include "web_vision.h"
#include "vision.h"
#include "traffic_history.h"
#include "esp_timer.h"
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"

static esp_err_t send_metrics(httpd_req_t *request)
{
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    const vision_metrics_t result = vision_metrics();
    char body[1024];
    const int length = snprintf(body, sizeof(body),
        "{\"enabled\":%s,\"error\":\"%s\",\"processed\":%lu,\"skipped\":%lu,"
        "\"decode_errors\":%lu,\"jpeg_copy_us\":%lu,\"decode_us\":%lu,"
        "\"preprocess_us\":%lu,\"roi_preprocess_us\":%lu,\"plate_us\":%lu,"
        "\"jpeg_copy_total_us\":%llu,\"decode_total_us\":%llu,\"roi_preprocess_total_us\":%llu,"
        "\"pipeline_total_us\":%llu,\"pipeline_max_us\":%lu,"
        "\"decoded_width\":%u,\"decoded_height\":%u,\"input_width\":%d,\"input_height\":%d,\"mean_luma\":%u,"
        "\"inference_us\":null,\"stream_frames_sent\":%u,"
        "\"internal_free\":%zu,\"internal_largest\":%zu,\"psram_free\":%zu,\"psram_largest\":%zu}",
        vision_is_enabled() ? "true" : "false", esp_err_to_name(result.error),
        (unsigned long)result.processed, (unsigned long)result.skipped,
        (unsigned long)result.decode_errors, (unsigned long)result.jpeg_copy_us,
        (unsigned long)result.decode_us, (unsigned long)result.roi_preprocess_us,
        (unsigned long)result.roi_preprocess_us, (unsigned long)result.plate_us,
        (unsigned long long)result.jpeg_copy_total_us,
        (unsigned long long)result.decode_total_us, (unsigned long long)result.roi_preprocess_total_us,
        (unsigned long long)result.pipeline_total_us,
        (unsigned long)result.pipeline_max_us, result.decoded_width, result.decoded_height,
        VISION_INPUT_SIDE, VISION_INPUT_SIDE, result.mean_luma, camera_web_frames_sent(),
        heap_caps_get_free_size(internal), heap_caps_get_largest_free_block(internal),
        heap_caps_get_free_size(psram), heap_caps_get_largest_free_block(psram));
    if (length < 0 || length >= sizeof(body)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Vision status unavailable");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, body, length);
}

static esp_err_t set_enabled(httpd_req_t *request)
{
    char header[2];
    if (request->content_len || httpd_req_get_hdr_value_str(request, "X-Traffic-Vision", header,
                        sizeof(header)) != ESP_OK || (strcmp(header, "0") && strcmp(header, "1"))) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected X-Traffic-Vision: 0 or 1");
    }
    if (!vision_set_enabled(header[0] == '1')) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Vision task unavailable");
    }
    return send_metrics(request);
}

static esp_err_t send_entries(httpd_req_t *request, const traffic_history_entry_t *entries,
                              uint32_t total)
{
    const unsigned count = total < TRAFFIC_HISTORY_LIMIT ? total : TRAFFIC_HISTORY_LIMIT;
    char body[TRAFFIC_HISTORY_LIMIT * 144 + 2];
    int length = 0;
    body[length++] = '[';
    for (unsigned i = 0; i < count; i++) {
        const uint32_t id = total - i;
        const traffic_history_entry_t *entry = &entries[(id - 1) % TRAFFIC_HISTORY_LIMIT];
        length += snprintf(body + length, sizeof(body) - length,
            "%s{\"id\":%lu,\"time_ms\":%llu,\"session\":%lu,\"on_red\":%s,"
            "\"signal\":\"North-South\",\"source\":\"ultrasonic\"}",
            i ? "," : "", (unsigned long)id, (unsigned long long)entry->time_ms,
            (unsigned long)entry->session, entry->on_red ? "true" : "false");
    }
    body[length++] = ']';
    return httpd_resp_send_chunk(request, body, length);
}

static esp_err_t send_violations(httpd_req_t *request)
{
    const traffic_history_snapshot_t history = traffic_history_snapshot();
    const vision_plate_t plate = vision_plate();
    const uint64_t now_ms = esp_timer_get_time() / 1000;
    const bool enabled = vision_is_enabled();
    const bool live = enabled && plate.time_ms && now_ms - plate.time_ms <= 1400;
    const plate_box_t bounds = plate.reading.box;
    char body[640];
    int length = snprintf(body, sizeof(body),
        "{\"uptime_ms\":%llu,\"enabled\":%s,\"total\":%lu,\"vehicles_total\":%lu,\"session\":%lu,"
        "\"storage\":{\"error\":\"%s\",\"saved_vehicles\":%lu,\"saved_crossings\":%lu,"
        "\"interval_s\":%u,\"payload_bytes\":%u},\"live\":",
        (unsigned long long)now_ms, enabled ? "true" : "false",
        (unsigned long)history.data.red_total, (unsigned long)history.data.vehicle_total,
        (unsigned long)history.data.session, esp_err_to_name(history.flash_error),
        (unsigned long)history.saved_vehicles, (unsigned long)history.saved_crossings,
        TRAFFIC_SAVE_INTERVAL_S, (unsigned)sizeof(history.data));
    if (live) {
        length += snprintf(body + length, sizeof(body) - length,
            "{\"text\":\"%s\",\"complete\":%s,\"box\":[%u,%u,%u,%u]}",
            plate.reading.visible_text, plate.reading.text[0] ? "true" : "false",
            bounds.left, bounds.top, bounds.right, bounds.bottom);
    } else {
        length += snprintf(body + length, sizeof(body) - length, "null");
    }
    length += snprintf(body + length, sizeof(body) - length, ",\"events\":");
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send_chunk(request, body, length);
    if (err == ESP_OK) err = send_entries(request, history.data.crossings, history.data.red_total);
    if (err == ESP_OK) err = httpd_resp_sendstr_chunk(request, ",\"vehicles\":");
    if (err == ESP_OK) err = send_entries(request, history.data.vehicles, history.data.vehicle_total);
    if (err == ESP_OK) err = httpd_resp_sendstr_chunk(request, "}");
    return err == ESP_OK ? httpd_resp_send_chunk(request, NULL, 0) : err;
}

esp_err_t vision_web_register(httpd_handle_t server)
{
    const httpd_uri_t get = {.uri = "/api/vision", .method = HTTP_GET, .handler = send_metrics};
    const httpd_uri_t post = {.uri = "/api/vision", .method = HTTP_POST, .handler = set_enabled};
    const httpd_uri_t violations = {.uri = "/api/violations", .method = HTTP_GET,
                                    .handler = send_violations};
    esp_err_t err = httpd_register_uri_handler(server, &get);
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(server, &post);
    }
    return err == ESP_OK ? httpd_register_uri_handler(server, &violations) : err;
}
