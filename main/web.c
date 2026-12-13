#include "diagnostics.h"
#include "web_vision.h"
#include "analytics_web.h"
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_wifi.h"

static const char *const TAG = "dashboard";
extern const char dashboard_start[] asm("_binary_dashboard_html_start");
extern const char dashboard_end[] asm("_binary_dashboard_html_end");

static esp_err_t send_dashboard(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, dashboard_start, dashboard_end - dashboard_start);
}

static esp_err_t send_status(httpd_req_t *request)
{
    char json[1536];
    const int length = diagnostics_json(json, sizeof(json));
    if (length < 0 || length >= sizeof(json)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status buffer exhausted");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, json, length);
}

static esp_err_t start_test(httpd_req_t *request)
{
    char header[2];
    if (request->content_len || httpd_req_get_hdr_value_str(request, "X-Traffic-Test", header,
                                                          sizeof(header)) != ESP_OK ||
        strcmp(header, "1") != 0) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid test request");
    }
    if (!diagnostics_bench_mode()) {
        httpd_resp_set_status(request, "409 Conflict");
        return httpd_resp_sendstr(request, "Select bench mode before testing outputs");
    }
    const test_id_t *test = request->user_ctx;
    if (!diagnostics_queue_test(*test)) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Test queue full");
    }
    httpd_resp_set_status(request, "202 Accepted");
    return httpd_resp_send(request, NULL, 0);
}

esp_err_t web_start(void)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "events");
    esp_netif_t *ap = esp_netif_create_default_wifi_ap();
    if (!ap) {
        return ESP_ERR_NO_MEM;
    }
    const wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi), TAG, "Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Wi-Fi storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "AP mode");
    wifi_config_t settings = {
        .ap = {
            .ssid = "Smart-Traffic-Lab",
            .password = "TrafficLab214",
            .channel = 6,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .max_connection = 4,
        },
    };
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &settings), TAG, "AP configuration");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "AP start");

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.max_open_sockets = 3;
    config.max_uri_handlers = 12;
    httpd_handle_t server;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &config), TAG, "HTTP start");
    static test_id_t lamps = TEST_LAMPS, buzzer = TEST_BUZZER, tft = TEST_TFT;
    const httpd_uri_t routes[] = {
        { .uri = "/", .method = HTTP_GET, .handler = send_dashboard },
        { .uri = "/api/status", .method = HTTP_GET, .handler = send_status },
        { .uri = "/api/test/lamps", .method = HTTP_POST, .handler = start_test, .user_ctx = &lamps },
        { .uri = "/api/test/buzzer", .method = HTTP_POST, .handler = start_test, .user_ctx = &buzzer },
        { .uri = "/api/test/tft", .method = HTTP_POST, .handler = start_test, .user_ctx = &tft },
    };
    for (unsigned i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        const esp_err_t err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) {
            httpd_stop(server);
            return err;
        }
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(vision_web_register(server));
    ESP_ERROR_CHECK_WITHOUT_ABORT(analytics_web_register(server));
    esp_netif_ip_info_t ip;
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(ap, &ip), TAG, "AP address");
    ESP_LOGI(TAG, "Smart-Traffic-Lab / http://" IPSTR "/", IP2STR(&ip.ip));
    ESP_ERROR_CHECK_WITHOUT_ABORT(camera_web_start());
    return ESP_OK;
}
