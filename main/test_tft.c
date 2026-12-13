#include "diagnostics.h"
#include <stdlib.h>
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Starting profile for common 1.44" 128x128 ST7735S modules.
enum { WIDTH = 128, HEIGHT = 128, X_OFFSET = 2, Y_OFFSET = 3 };
static spi_device_handle_t panel;

static esp_err_t send(bool data, const void *bytes, size_t length)
{
    gpio_set_level(PIN_TFT_DC, data);
    spi_transaction_t transaction = { .length = length * 8, .tx_buffer = bytes };
    return spi_device_polling_transmit(panel, &transaction);
}

static esp_err_t command(uint8_t code, const uint8_t *args, size_t count)
{
    gpio_set_level(PIN_TFT_CS, 0);
    esp_err_t err = send(false, &code, 1);
    if (err == ESP_OK && count) {
        err = send(true, args, count);
    }
    gpio_set_level(PIN_TFT_CS, 1);
    return err;
}

esp_err_t tft_init(void)
{
    const gpio_config_t pins = {
        .pin_bit_mask = BIT64(PIN_TFT_DC) | BIT64(PIN_TFT_RESET) | BIT64(PIN_TFT_CS),
        .mode = GPIO_MODE_OUTPUT,
    };
    const spi_bus_config_t bus = {
        .mosi_io_num = PIN_TFT_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_TFT_SCK,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
        .data4_io_num = -1, .data5_io_num = -1, .data6_io_num = -1, .data7_io_num = -1,
        .max_transfer_sz = WIDTH * 2,
    };
    const spi_device_interface_config_t config = {
        .clock_speed_hz = 4000000, .spics_io_num = -1, .queue_size = 1,
    };
    gpio_set_level(PIN_TFT_CS, 1);
    ESP_RETURN_ON_ERROR(gpio_config(&pins), "TFT", "control pins");
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), "TFT", "bus");
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &config, &panel), "TFT", "panel");
    gpio_set_level(PIN_TFT_RESET, 0);
    vTaskDelay(pdMS_TO_TICKS(30));
    gpio_set_level(PIN_TFT_RESET, 1);
    vTaskDelay(pdMS_TO_TICKS(150));

    ESP_RETURN_ON_ERROR(command(0x01, NULL, 0), "TFT", "SWRESET");
    vTaskDelay(pdMS_TO_TICKS(150));
    ESP_RETURN_ON_ERROR(command(0x11, NULL, 0), "TFT", "SLPOUT");
    vTaskDelay(pdMS_TO_TICKS(150));
    ESP_RETURN_ON_ERROR(command(0x3a, (const uint8_t[]){0x05}, 1), "TFT", "RGB565");
    ESP_RETURN_ON_ERROR(command(0x36, (const uint8_t[]){0x08}, 1), "TFT", "MADCTL");
    ESP_RETURN_ON_ERROR(command(0x13, NULL, 0), "TFT", "NORON");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(command(0x29, NULL, 0), "TFT", "DISPON");
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;
}

esp_err_t tft_draw(tft_row_fn draw_row, const void *context)
{
    const uint8_t columns[] = {0, X_OFFSET, 0, X_OFFSET + WIDTH - 1};
    const uint8_t rows[] = {0, Y_OFFSET, 0, Y_OFFSET + HEIGHT - 1};
    ESP_RETURN_ON_ERROR(command(0x2a, columns, sizeof(columns)), "TFT", "CASET");
    ESP_RETURN_ON_ERROR(command(0x2b, rows, sizeof(rows)), "TFT", "RASET");
    uint8_t *row = heap_caps_malloc(WIDTH * 2, MALLOC_CAP_DMA);
    if (!row) {
        return ESP_ERR_NO_MEM;
    }
    // Keep the panel selected from RAMWR through the last row of pixel data.
    const uint8_t write_ram = 0x2c;
    gpio_set_level(PIN_TFT_CS, 0);
    esp_err_t err = send(false, &write_ram, 1);
    for (int y = 0; y < HEIGHT && err == ESP_OK; y++) {
        // Rotate the image by 180 degrees within the panel's existing address window.
        draw_row(HEIGHT - 1 - y, row, context);
        for (int left = 0, right = (WIDTH - 1) * 2; left < right; left += 2, right -= 2) {
            const uint8_t high = row[left];
            const uint8_t low = row[left + 1];
            row[left] = row[right];
            row[left + 1] = row[right + 1];
            row[right] = high;
            row[right + 1] = low;
        }
        err = send(true, row, WIDTH * 2);
    }
    gpio_set_level(PIN_TFT_CS, 1);
    free(row);
    return err;
}

static void pattern_row(int y, uint8_t row[256], const void *context)
{
    (void)context;
    const uint16_t colors[][2] = {{0xf800, 0x07e0}, {0x001f, 0xffff}};
    for (int x = 0; x < WIDTH; x++) {
        const bool border = x < 3 || x >= WIDTH - 3 || y < 3 || y >= HEIGHT - 3;
        const uint16_t color = border ? 0 : colors[y >= HEIGHT / 2][x >= WIDTH / 2];
        row[2 * x] = color >> 8;
        row[2 * x + 1] = color;
    }
}

esp_err_t tft_show_pattern(void)
{
    return tft_draw(pattern_row, NULL);
}
