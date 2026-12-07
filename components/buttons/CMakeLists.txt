idf_component_register(
    SRCS "button_debouncer.cpp" "buttons.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio
    PRIV_REQUIRES esp_timer hardware_config
)
