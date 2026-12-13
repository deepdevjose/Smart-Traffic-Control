#include "web_vision.h"
#include "vision.h"
#include "plate.h"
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

static esp_err_t send_violations(httpd_req_t *request)
{
    const plate_log_t log = vision_plate_log();
    const uint64_t now_ms = esp_timer_get_time() / 1000;
    const bool visible = log.last.text[0] && now_ms - log.seen_ms <= 1500;
    char body[960];
    int length = snprintf(body, sizeof(body),
        "{\"uptime_ms\":%llu,\"enabled\":%s,\"total\":%lu,\"plate\":\"%s\",\"y_pct\":%u,\"events\":[",
        (unsigned long long)now_ms, vision_is_enabled() ? "true" : "false",
        (unsigned long)log.total, visible ? log.last.text : "", visible ? log.last.y_percent : 0);
    const unsigned count = log.total < PLATE_HISTORY ? log.total : PLATE_HISTORY;
    for (unsigned i = 0; i < count; i++) {
        const unsigned id = log.total - i;
        const plate_event_t *event = &log.events[(id - 1) % PLATE_HISTORY];
        length += snprintf(body + length, sizeof(body) - length,
            "%s{\"id\":%u,\"plate\":\"%s\",\"time_ms\":%llu,\"signal\":\"North-South\"}",
            i ? "," : "", id, event->text, (unsigned long long)event->time_ms);
    }
    memcpy(body + length, "]}", 2);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, body, length + 2);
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
