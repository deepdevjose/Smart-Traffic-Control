#pragma once

#include <cstddef>
#include <cstdint>

#include "driver/gpio.h"

using rmt_channel_handle_t = void*;
constexpr int RMT_CLK_SRC_DEFAULT = 0;

struct rmt_symbol_word_t {
    std::uint32_t duration0;
    std::uint32_t level0;
    std::uint32_t duration1;
    std::uint32_t level1;
};

struct rmt_rx_done_event_data_t {
    rmt_symbol_word_t* received_symbols;
    std::size_t num_symbols;
};

using rmt_rx_done_callback_t = bool (*)(rmt_channel_handle_t, const rmt_rx_done_event_data_t*, void*);

struct rmt_rx_event_callbacks_t {
    rmt_rx_done_callback_t on_recv_done;
};

struct rmt_rx_channel_config_t {
    gpio_num_t gpio_num;
    int clk_src;
    std::uint32_t resolution_hz;
    std::size_t mem_block_symbols;
};

struct rmt_receive_config_t {
    std::uint32_t signal_range_min_ns;
    std::uint32_t signal_range_max_ns;
};

esp_err_t rmt_new_rx_channel(const rmt_rx_channel_config_t* config, rmt_channel_handle_t* result);
esp_err_t rmt_rx_register_event_callbacks(rmt_channel_handle_t channel, const rmt_rx_event_callbacks_t* callbacks, void* user);
esp_err_t rmt_receive(rmt_channel_handle_t channel, void* buffer, std::size_t size, const rmt_receive_config_t* config);
esp_err_t rmt_enable(rmt_channel_handle_t channel);
esp_err_t rmt_disable(rmt_channel_handle_t channel);
