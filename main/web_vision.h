#pragma once
#include "esp_http_server.h"

esp_err_t vision_web_register(httpd_handle_t server);
unsigned camera_web_frames_sent(void);
