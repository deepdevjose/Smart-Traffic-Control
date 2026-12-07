#pragma once

#include "driver/gpio.h"

namespace smart_traffic::hardware::pins {

inline constexpr gpio_num_t ultrasonic_trigger = GPIO_NUM_4;
inline constexpr gpio_num_t ultrasonic_echo = GPIO_NUM_5;

inline constexpr gpio_num_t emergency_button = GPIO_NUM_6;
inline constexpr gpio_num_t north_south_button = GPIO_NUM_7;
inline constexpr gpio_num_t east_west_button = GPIO_NUM_13;

inline constexpr gpio_num_t display_reset = GPIO_NUM_8;
inline constexpr gpio_num_t display_data_command = GPIO_NUM_9;
inline constexpr gpio_num_t display_chip_select = GPIO_NUM_10;
inline constexpr gpio_num_t display_mosi = GPIO_NUM_11;
inline constexpr gpio_num_t display_clock = GPIO_NUM_12;

inline constexpr gpio_num_t traffic_red = GPIO_NUM_15;
inline constexpr gpio_num_t traffic_yellow = GPIO_NUM_16;
inline constexpr gpio_num_t traffic_green = GPIO_NUM_17;
inline constexpr gpio_num_t buzzer = GPIO_NUM_18;

namespace reserved {
inline constexpr gpio_num_t unused_14 = GPIO_NUM_14;
inline constexpr gpio_num_t usb_d_minus = GPIO_NUM_19;
inline constexpr gpio_num_t usb_d_plus = GPIO_NUM_20;
inline constexpr gpio_num_t opi_psram_33 = GPIO_NUM_33;
inline constexpr gpio_num_t opi_psram_34 = GPIO_NUM_34;
inline constexpr gpio_num_t opi_psram_35 = GPIO_NUM_35;
inline constexpr gpio_num_t opi_psram_36 = GPIO_NUM_36;
inline constexpr gpio_num_t opi_psram_37 = GPIO_NUM_37;
inline constexpr gpio_num_t uart_tx = GPIO_NUM_43;
inline constexpr gpio_num_t uart_rx = GPIO_NUM_44;
}  // namespace reserved

}  // namespace smart_traffic::hardware::pins
