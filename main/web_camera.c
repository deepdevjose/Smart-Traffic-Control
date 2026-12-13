#include "diagnostics.h"
#include "web_vision.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MJPEG_BOUNDARY "smart-traffic-frame"

static atomic_uint frames_sent;

unsigned camera_web_frames_sent(void)
{
    return atomic_load_explicit(&frames_sent, memory_order_relaxed);
}

static esp_err_t send_stream(httpd_req_t *request)
{
    uint8_t *jpeg = heap_caps_malloc(CAMERA_JPEG_CAPACITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!jpeg) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Video buffer unavailable");
    }

    uint32_t sequence = 0;
    bool started = false;
    esp_err_t err = ESP_OK;
    int64_t deadline = esp_timer_get_time() + 3000000;
    while (err == ESP_OK && esp_timer_get_time() < deadline) {
        const size_t size = camera_copy_jpeg(jpeg, &sequence, NULL);
        if (!size) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        if (!started) {
            httpd_resp_set_type(request, "multipart/x-mixed-replace; boundary=" MJPEG_BOUNDARY);
            httpd_resp_set_hdr(request, "Cache-Control", "no-store");
            started = true;
        }
        char header[120];
        const int length = snprintf(header, sizeof(header),
                                    "--" MJPEG_BOUNDARY "\r\nContent-Type: image/jpeg\r\n"
                                    "Content-Length: %zu\r\n\r\n", size);
        err = httpd_resp_send_chunk(request, header, length);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(request, (const char *)jpeg, size);
        }
        if (err == ESP_OK) {
            err = httpd_resp_sendstr_chunk(request, "\r\n");
        }
        if (err == ESP_OK) {
            atomic_fetch_add_explicit(&frames_sent, 1, memory_order_relaxed);
        }
        deadline = esp_timer_get_time() + 3000000;
        vTaskDelay(pdMS_TO_TICKS(60));
    }

    free(jpeg);
    if (!started) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Waiting for camera frames");
    }
    if (err == ESP_OK) {
        err = httpd_resp_sendstr_chunk(request, "--" MJPEG_BOUNDARY "--\r\n");
        if (err == ESP_OK) {
            httpd_resp_send_chunk(request, NULL, 0);
        }
    }
    // Close the connection so a paused or disconnected viewer releases its socket.
    return ESP_FAIL;
}

esp_err_t camera_web_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 81;
    config.ctrl_port++;
    config.max_open_sockets = 1;
    config.max_uri_handlers = 1;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;

    httpd_handle_t server;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t route = { .uri = "/stream", .method = HTTP_GET, .handler = send_stream };
    err = httpd_register_uri_handler(server, &route);
    if (err != ESP_OK) {
        httpd_stop(server);
    }
    return err;
}
