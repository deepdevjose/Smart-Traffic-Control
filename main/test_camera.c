#include "diagnostics.h"
#include "vision.h"
#include "traffic_analytics.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "usb/uvc_host.h"

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t devices;
static SemaphoreHandle_t jpeg_lock;
static uint8_t *jpeg;
static size_t jpeg_size;
static uint32_t jpeg_sequence;
static uint32_t jpeg_red_period;
static int64_t jpeg_time_us;
static atomic_bool disconnected;
static atomic_int transfer_error;
static const char *const TAG = "camera";
static int64_t last_frame_us;
static camera_result_t latest = { .phase = CAMERA_WAITING };

static void set_phase(camera_phase_t phase, esp_err_t error)
{
    portENTER_CRITICAL(&lock);
    latest.phase = phase;
    latest.error = error;
    portEXIT_CRITICAL(&lock);
}

static void device_event(const uvc_host_driver_event_data_t *event, void *ctx)
{
    if (event->type == UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED) {
        xQueueOverwrite(devices, event);
    }
}

static void stream_event(const uvc_host_stream_event_data_t *event, void *ctx)
{
    if (event->type == UVC_HOST_DEVICE_DISCONNECTED) {
        atomic_store(&disconnected, true);
    }
    if (event->type == UVC_HOST_TRANSFER_ERROR) {
        atomic_store(&transfer_error, event->transfer_error.error);
    }
}

#ifdef SMART_TRAFFIC_TEST_UVC_STALL
static bool inject_frame_loss(void)
{
    static unsigned frames;
    static int64_t loss_until;
    const int64_t now = esp_timer_get_time();
    if (frames < 20 && ++frames == 20) {
        loss_until = now + 4500000;
        ESP_LOGI(TAG, "Injecting a 4.5 s loss of frames");
    }
    return now < loss_until;
}
#endif

static bool frame_received(const uvc_host_frame_t *frame, void *ctx)
{
#ifdef SMART_TRAFFIC_TEST_UVC_STALL
    if (inject_frame_loss()) {
        return true;
    }
#endif
    if (!atomic_load(&disconnected) && atomic_load(&transfer_error) == ESP_OK &&
        frame->data_len >= 4 && frame->data[0] == 0xff && frame->data[1] == 0xd8 &&
        frame->data[frame->data_len - 2] == 0xff && frame->data[frame->data_len - 1] == 0xd9) {
        const int64_t now = esp_timer_get_time();
        const uint32_t red_period = north_south_sample().red_period;
        portENTER_CRITICAL(&lock);
        latest.phase = CAMERA_RECEIVING;
        latest.error = ESP_OK;
        latest.width = frame->vs_format.h_res;
        latest.height = frame->vs_format.v_res;
        latest.frames++;
        latest.frames_received_total++;
        latest.bytes = frame->data_len;
        last_frame_us = now;
        portEXIT_CRITICAL(&lock);

        // The UVC driver reclaims its frame when this callback returns.
        if (jpeg && frame->data_len <= CAMERA_JPEG_CAPACITY &&
            xSemaphoreTake(jpeg_lock, 0) == pdTRUE) {
            memcpy(jpeg, frame->data, frame->data_len);
            jpeg_size = frame->data_len;
            jpeg_time_us = now;
            jpeg_red_period = red_period;
            jpeg_sequence++;
            xSemaphoreGive(jpeg_lock);
            vision_frame_available();
        }
    }
    return true;
}

static esp_err_t select_format(const uvc_host_driver_event_data_t *event,
                               uvc_host_stream_format_t *format)
{
    size_t count = event->device_connected.frame_info_num;
    if (!count) {
        return ESP_ERR_NOT_FOUND;
    }
    uvc_host_frame_info_t *frames = calloc(count, sizeof(*frames));
    if (!frames) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = uvc_host_get_frame_list(event->device_connected.dev_addr,
                                          event->device_connected.uvc_stream_index,
                                          (uvc_host_frame_info_t (*)[])frames, &count);
    if (err == ESP_OK) {
        err = ESP_ERR_NOT_SUPPORTED;
        unsigned smallest = UINT32_MAX;
        for (size_t i = 0; i < count; i++) {
            const unsigned area = frames[i].h_res * frames[i].v_res;
            if (frames[i].format == UVC_VS_FORMAT_MJPEG && area < smallest) {
                smallest = area;
                *format = (uvc_host_stream_format_t){
                    .h_res = frames[i].h_res,
                    .v_res = frames[i].v_res,
                    .format = UVC_VS_FORMAT_MJPEG,
                };
                err = ESP_OK;
            }
        }
    }
    free(frames);
    return err;
}

static void clear_cached_frame(void)
{
    if (jpeg && xSemaphoreTake(jpeg_lock, portMAX_DELAY) == pdTRUE) {
        jpeg_size = 0;
        xSemaphoreGive(jpeg_lock);
    }
}

static bool device_present(uint8_t address)
{
    uint8_t addresses[16];
    int count = 0;
    if (usb_host_device_addr_list_fill(sizeof(addresses), addresses, &count) != ESP_OK) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (addresses[i] == address) {
            return true;
        }
    }
    return false;
}

static esp_err_t watch_stream(bool *recovering)
{
    const int64_t started_us = esp_timer_get_time();
    while (!atomic_load(&disconnected)) {
        const esp_err_t failure = atomic_load(&transfer_error);
        if (failure != ESP_OK) {
            return failure;
        }
        const camera_result_t snapshot = camera_result();
        if (snapshot.frames && *recovering) {
            *recovering = false;
            analytics_emit((analytics_event_t){.kind = EVENT_UVC_RECOVERY, .approach = ANALYTICS_ALL,
                .uptime_ms = esp_timer_get_time() / 1000});
        }
        if (snapshot.phase == CAMERA_FAILED) {
            return snapshot.error;
        }
        if (!snapshot.frames && esp_timer_get_time() - started_us >= 5000000) {
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return ESP_ERR_NOT_FOUND;
}

static void camera_task(void *ctx)
{
    uvc_host_driver_event_data_t event;
    TickType_t retry_delay = portMAX_DELAY;
    bool recovering = false;
    for (;;) {
        if (xQueueReceive(devices, &event, retry_delay) == pdTRUE) {
            retry_delay = pdMS_TO_TICKS(500);
        } else if (!device_present(event.device_connected.dev_addr)) {
            set_phase(CAMERA_WAITING, ESP_OK);
            retry_delay = portMAX_DELAY;
            continue;
        }
        clear_cached_frame();
        atomic_store(&disconnected, false);
        atomic_store(&transfer_error, ESP_OK);
        portENTER_CRITICAL(&lock);
        latest = (camera_result_t){ .phase = CAMERA_OPENING, .frames_received_total = latest.frames_received_total };
        portEXIT_CRITICAL(&lock);

        uvc_host_stream_config_t config = {
            .event_cb = stream_event,
            .frame_cb = frame_received,
            .usb = {
                .dev_addr = event.device_connected.dev_addr,
                .vid = 0x349c,
                .pid = 0x3307,
                .uvc_stream_index = event.device_connected.uvc_stream_index,
            },
            .advanced = {
                .number_of_frame_buffers = 2,
                .frame_heap_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                .number_of_urbs = 3,
            },
        };
        uvc_host_stream_hdl_t stream = NULL;
        esp_err_t err = select_format(&event, &config.vs_format);
        if (err == ESP_OK) {
            err = uvc_host_stream_open(&config, pdMS_TO_TICKS(1500), &stream);
        }
        if (err == ESP_OK) {
            set_phase(CAMERA_STREAMING, ESP_OK);
            err = uvc_host_stream_start(stream);
        }
        if (err == ESP_OK) {
            err = watch_stream(&recovering);
        }
        const bool had_frames = camera_result().frames != 0;
        if (stream) {
            // Retry closing a busy handle before starting a replacement session.
            esp_err_t close_error;
            while ((close_error = uvc_host_stream_close(stream)) != ESP_OK) {
                set_phase(CAMERA_FAILED, close_error);
                vTaskDelay(pdMS_TO_TICKS(500));
            }
        }
        clear_cached_frame();
        if (atomic_load(&disconnected) || !device_present(event.device_connected.dev_addr)) {
            recovering |= had_frames;
            set_phase(CAMERA_WAITING, ESP_OK);
            retry_delay = portMAX_DELAY;
        } else {
            recovering = true;
            analytics_emit((analytics_event_t){.kind = EVENT_UVC_ERROR, .approach = ANALYTICS_ALL,
                .uptime_ms = esp_timer_get_time() / 1000, .value = err});
            set_phase(CAMERA_FAILED, err);
            if (err == ESP_ERR_NOT_SUPPORTED) {
                retry_delay = portMAX_DELAY;
            } else if (had_frames) {
                retry_delay = pdMS_TO_TICKS(500);
            } else if (retry_delay < pdMS_TO_TICKS(4000)) {
                retry_delay *= 2;
            }
            ESP_LOGW(TAG, "UVC session ended: %s", esp_err_to_name(err));
        }
    }
}

static void host_task(void *ctx)
{
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
    }
}

esp_err_t camera_init(void)
{
    jpeg = heap_caps_malloc(CAMERA_JPEG_CAPACITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (jpeg) {
        jpeg_lock = xSemaphoreCreateMutex();
        if (!jpeg_lock) {
            free(jpeg);
            jpeg = NULL;
        }
    }
    devices = xQueueCreate(1, sizeof(uvc_host_driver_event_data_t));
    if (!devices) {
        set_phase(CAMERA_FAILED, ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    const usb_host_config_t host = { .intr_flags = ESP_INTR_FLAG_LEVEL1 };
    esp_err_t err = usb_host_install(&host);
    if (err == ESP_OK) {
        const uvc_host_driver_config_t driver = {
            .create_background_task = true,
            .driver_task_priority = 5,
            .driver_task_stack_size = 4096,
            .xCoreID = tskNO_AFFINITY,
            .event_cb = device_event,
        };
        err = uvc_host_install(&driver);
        if (err != ESP_OK) {
            usb_host_uninstall();
        }
    }
    if (err == ESP_OK) {
        TaskHandle_t camera_handle;
        if (xTaskCreate(camera_task, "camera_test", 4096, NULL, 4, &camera_handle) != pdPASS) {
            err = ESP_ERR_NO_MEM;
        } else if (xTaskCreate(host_task, "usb_host", 4096, NULL, 5, NULL) != pdPASS) {
            vTaskDelete(camera_handle);
            err = ESP_ERR_NO_MEM;
        }
        if (err != ESP_OK) {
            uvc_host_uninstall();
            usb_host_uninstall();
        }
    }
    if (err != ESP_OK) {
        vQueueDelete(devices);
        set_phase(CAMERA_FAILED, err);
    }
    return err;
}

camera_result_t camera_result(void)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    camera_result_t snapshot = latest;
    if (snapshot.phase == CAMERA_RECEIVING && now - last_frame_us > 3000000) {
        snapshot.phase = CAMERA_FAILED;
        snapshot.error = ESP_ERR_TIMEOUT;
    }
    portEXIT_CRITICAL(&lock);
    return snapshot;
}

static size_t copy_jpeg(uint8_t *buffer, uint32_t *sequence, uint64_t *time_ms, uint32_t red_period)
{
    if (!jpeg || atomic_load(&disconnected) || atomic_load(&transfer_error) != ESP_OK ||
        xSemaphoreTake(jpeg_lock, 0) != pdTRUE) {
        return 0;
    }
    size_t size = 0;
    if (jpeg_size && jpeg_sequence != *sequence && (!red_period || jpeg_red_period == red_period) &&
        esp_timer_get_time() - jpeg_time_us < 1500000) {
        size = jpeg_size;
        memcpy(buffer, jpeg, size);
        *sequence = jpeg_sequence;
        if (time_ms) {
            *time_ms = jpeg_time_us / 1000;
        }
    }
    xSemaphoreGive(jpeg_lock);
    return size;
}

size_t camera_copy_jpeg(uint8_t *buffer, uint32_t *sequence, uint64_t *time_ms)
{
    return copy_jpeg(buffer, sequence, time_ms, 0);
}

size_t camera_copy_red_jpeg(uint8_t *buffer, uint32_t red_period, uint64_t *time_ms)
{
    uint32_t sequence = 0;
    return red_period ? copy_jpeg(buffer, &sequence, time_ms, red_period) : 0;
}
