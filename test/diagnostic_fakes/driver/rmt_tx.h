#pragma once

#include "driver/rmt_rx.h"

using rmt_encoder_handle_t = void*;

struct rmt_tx_done_event_data_t {
    std::size_t num_symbols;
};

using rmt_tx_done_callback_t = bool (*)(rmt_channel_handle_t, const rmt_tx_done_event_data_t*, void*);

struct rmt_tx_event_callbacks_t {
    rmt_tx_done_callback_t on_trans_done;
};

struct rmt_tx_channel_config_t {
    gpio_num_t gpio_num;
    int clk_src;
    std::uint32_t resolution_hz;
    std::size_t mem_block_symbols;
    std::size_t trans_queue_depth;
};

struct rmt_copy_encoder_config_t {};

struct rmt_transmit_config_t {
    struct {
        bool queue_nonblocking;
    } flags;
};

esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t* config, rmt_channel_handle_t* result);
esp_err_t rmt_tx_register_event_callbacks(rmt_channel_handle_t channel, const rmt_tx_event_callbacks_t* callbacks, void* user);
esp_err_t rmt_new_copy_encoder(const rmt_copy_encoder_config_t* config, rmt_encoder_handle_t* result);
esp_err_t rmt_transmit(rmt_channel_handle_t channel, rmt_encoder_handle_t encoder,
                       const void* payload, std::size_t size, const rmt_transmit_config_t* config);
