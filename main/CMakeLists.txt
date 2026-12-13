idf_component_register(
    SRCS "plate.c" "plate_card.c" "app.c" "web.c" "web_camera.c" "vision.c" "web_vision.c" "traffic.c" "traffic_display.c" "test_buttons.c" "test_ultrasonic.c" "ultrasonic_passage.c"
         "test_lamps.c" "test_buzzer.c" "test_tft.c" "test_camera.c" "traffic_history.c"
         "traffic_analytics.c" "analytics_model.c" "analytics_web.c" "violation_evidence.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_driver_rmt esp_wifi
                  esp_event esp_netif nvs_flash esp_http_server esp_timer esp_partition
    EMBED_FILES "dashboard.html" "analytics.js")

if(SMART_TRAFFIC_TEST_UVC_STALL)
    set_property(SOURCE "test_camera.c" APPEND PROPERTY COMPILE_DEFINITIONS SMART_TRAFFIC_TEST_UVC_STALL)
endif()

if(SMART_TRAFFIC_TEST_EVIDENCE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SMART_TRAFFIC_TEST_EVIDENCE)
endif()
