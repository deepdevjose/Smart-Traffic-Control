idf_component_register(
    SRCS "diagnostics.cpp" "protocol.cpp" "outputs.cpp" "button_test.cpp" "ultrasonic_test.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES buttons ultrasonic hardware_config esp_driver_gpio esp_driver_uart
                  esp_driver_rmt esp_timer esp_psram
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
