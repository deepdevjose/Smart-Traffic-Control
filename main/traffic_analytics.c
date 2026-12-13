#include "analytics_model.h"
#include "diagnostics.h"
#include "violation_evidence.h"
#include "vision.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_littlefs.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define DATA_PARTITION "traffic_data"
#define DATA_ROOT "/traffic"
#define INDEX DATA_ROOT "/summary.v1"
#define INDEX_TEMP DATA_ROOT "/summary.tmp"

enum { MODEL_VERSION = 2, RECORD_MAGIC = 0xa671, BATCH_SIZE = 96, SEGMENT_BYTES = 2 * 1024 * 1024 };
typedef struct {
    const char *path;
    uint32_t first_id, last_id, session;
    size_t bytes;
} segment_t;

static segment_t older = {.path = DATA_ROOT "/events.old"};
static segment_t current = {.path = DATA_ROOT "/events.v1"};
static analytics_model_t model;
static analytics_event_t batch[BATCH_SIZE];
static QueueHandle_t pending;
static SemaphoreHandle_t data_lock;
static portMUX_TYPE clock_lock = portMUX_INITIALIZER_UNLOCKED;
static uint64_t utc_offset, synchronized_at;
static uint32_t session;
static atomic_uint dropped, in_flight;
static atomic_int storage_error = ESP_ERR_INVALID_STATE;
static traffic_mode_t boot_mode;

static uint64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

uint64_t analytics_utc_at(uint64_t uptime_ms)
{
    portENTER_CRITICAL(&clock_lock);
    const uint64_t offset = uptime_ms >= synchronized_at ? utc_offset : 0;
    portEXIT_CRITICAL(&clock_lock);
    return offset ? offset + uptime_ms : 0;
}

void analytics_emit(analytics_event_t event)
{
    if (!pending) return;
    event.utc_ms = analytics_utc_at(event.uptime_ms);
    event.mode = boot_mode;
    if (xQueueSend(pending, &event, 0) != pdTRUE) {
        atomic_fetch_add(&dropped, 1);
        return;
    }
#ifndef SMART_TRAFFIC_TEST_EVIDENCE
    if (event.kind == EVENT_VEHICLE && (event.flags & ANALYTICS_ON_RED) && event.utc_ms) {
        evidence_request(event.uptime_ms, event.utc_ms, event.red_period);
    }
#endif
}

bool analytics_sync_clock(uint64_t utc_ms)
{
    if (utc_ms < UINT64_C(1704067200000) || utc_ms >= UINT64_C(4102444800000)) return false;
    if (!pending) return false;
    const uint64_t now = now_ms();
    bool changed = false;
    portENTER_CRITICAL(&clock_lock);
    if (!utc_offset && utc_ms > now) {
        utc_offset = utc_ms - now;
        synchronized_at = now;
        changed = true;
    }
    portEXIT_CRITICAL(&clock_lock);
    if (changed) analytics_emit((analytics_event_t){.kind = EVENT_CLOCK, .approach = ANALYTICS_ALL,
        .mode = boot_mode, .uptime_ms = now});
    return true;
}

static bool erased_partition(void)
{
    const esp_partition_t *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, DATA_PARTITION);
    if (!partition) return false;
    uint32_t buffer[128];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(buffer)) {
        if (esp_partition_read(partition, offset, buffer, sizeof(buffer)) != ESP_OK) return false;
        for (unsigned i = 0; i < sizeof(buffer) / sizeof(buffer[0]); i++) {
            if (buffer[i] != UINT32_MAX) return false;
        }
        if (offset % 65536 == 0) vTaskDelay(1);
    }
    return true;
}

static esp_err_t mount_log(void)
{
    const esp_vfs_littlefs_conf_t config = {
        .base_path = DATA_ROOT, .partition_label = DATA_PARTITION,
        .format_if_mount_failed = false,
    };
    esp_err_t error = esp_vfs_littlefs_register(&config);
    if (error == ESP_FAIL && erased_partition()) {
        error = esp_littlefs_format(DATA_PARTITION);
        if (error == ESP_OK) error = esp_vfs_littlefs_register(&config);
    }
    return error;
}

static bool inspect_segment(segment_t *segment)
{
    const int fd = open(segment->path, O_RDWR);
    if (fd < 0) return errno == ENOENT;
    struct stat st;
    bool ok = fstat(fd, &st) == 0;
    if (ok) {
        segment->bytes = st.st_size - st.st_size % sizeof(analytics_event_t);
        if (segment->bytes != st.st_size) ok = ftruncate(fd, segment->bytes) == 0 && fsync(fd) == 0;
    }
    if (ok && segment->bytes) {
        analytics_event_t first, last;
        ok = read(fd, &first, sizeof(first)) == sizeof(first) &&
            lseek(fd, segment->bytes - sizeof(last), SEEK_SET) >= 0 &&
            read(fd, &last, sizeof(last)) == sizeof(last) &&
            first.reserved == RECORD_MAGIC && last.reserved == RECORD_MAGIC &&
            first.id && last.id >= first.id &&
            last.id - first.id + 1 == segment->bytes / sizeof(last);
        if (ok) {
            segment->first_id = first.id;
            segment->last_id = last.id;
            segment->session = last.session;
        }
    }
    close(fd);
    return ok;
}

static unsigned read_segment(const segment_t *segment, uint32_t first,
                             analytics_event_t *events, unsigned capacity)
{
    if (!segment->first_id || first < segment->first_id || first > segment->last_id) return 0;
    unsigned count = segment->last_id - first + 1;
    if (count > capacity) count = capacity;
    const int fd = open(segment->path, O_RDONLY);
    if (fd < 0) return 0;
    const off_t offset = (first - segment->first_id) * sizeof(*events);
    const ssize_t size = lseek(fd, offset, SEEK_SET) >= 0 ? read(fd, events, count * sizeof(*events)) : -1;
    close(fd);
    unsigned valid = 0;
    while (size > 0 && valid < size / sizeof(*events) &&
           events[valid].id == first + valid && events[valid].reserved == RECORD_MAGIC) {
        valid++;
    }
    return valid;
}

static bool restore_model(void)
{
    if (!inspect_segment(&older) || !inspect_segment(&current)) return false;
    if (older.last_id && current.first_id && older.last_id + 1 != current.first_id) return false;
    const uint32_t last = current.last_id ? current.last_id : older.last_id;
    const int fd = open(INDEX, O_RDONLY);
    bool loaded = false;
    if (fd >= 0) {
        loaded = read(fd, &model, sizeof(model)) == sizeof(model) &&
            model.version == MODEL_VERSION && model.summary.last_id <= last;
        close(fd);
    }
    if (!loaded) memset(&model, 0, sizeof(model));
    model.version = MODEL_VERSION;
    uint32_t id = model.summary.last_id + 1;
    const uint32_t first = older.first_id ? older.first_id : current.first_id;
    if (id < first) id = first;
    while (id <= last) {
        const unsigned count = read_segment(id <= older.last_id ? &older : &current, id, batch, BATCH_SIZE);
        if (!count) return false;
        for (unsigned i = 0; i < count; i++) analytics_accumulate(&model, &batch[i]);
        id += count;
        vTaskDelay(1);
    }
    session = (current.session ? current.session : older.session) + 1;
    return true;
}

static bool save_model(void)
{
    const int fd = open(INDEX_TEMP, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    bool ok = write(fd, &model, sizeof(model)) == sizeof(model) && fsync(fd) == 0;
    if (close(fd)) ok = false;
    if (ok) ok = rename(INDEX_TEMP, INDEX) == 0;
    return ok;
}

static bool append_batch(unsigned count)
{
    const size_t bytes = count * sizeof(*batch);
    if (current.bytes && current.bytes + bytes > SEGMENT_BYTES) {
        if (!save_model() || rename(current.path, older.path)) return false;
        const char *old_path = older.path;
        older = current;
        older.path = old_path;
        current = (segment_t){.path = DATA_ROOT "/events.v1"};
    }

    const int fd = open(current.path, O_CREAT | O_WRONLY, 0644);
    if (fd < 0) return false;
    const bool ok = lseek(fd, current.bytes, SEEK_SET) >= 0 &&
        write(fd, batch, bytes) == bytes && fsync(fd) == 0;
    if (!ok) {
        const bool rolled_back = ftruncate(fd, current.bytes) == 0 && fsync(fd) == 0;
        if (!rolled_back) atomic_store(&storage_error, ESP_ERR_INVALID_STATE);
        close(fd);
        return false;
    }
    close(fd);
    if (!current.first_id) current.first_id = batch[0].id;
    current.last_id = batch[count - 1].id;
    current.session = session;
    current.bytes += bytes;
    for (unsigned i = 0; i < count; i++) analytics_accumulate(&model, &batch[i]);
    return true;
}

static void record_health(void)
{
    static unsigned valid, missing, received, processed, errors;
    const ultrasonic_result_t echo = ultrasonic_result();
    const camera_result_t camera = camera_result();
    const vision_metrics_t vision = vision_metrics();
    const uint64_t now = now_ms();
    analytics_emit((analytics_event_t){.kind = EVENT_ULTRASONIC, .approach = TRAFFIC_NS,
        .mode = boot_mode, .uptime_ms = now, .value = echo.valid - valid, .auxiliary = echo.missing - missing});
    analytics_emit((analytics_event_t){.kind = EVENT_CAMERA, .approach = ANALYTICS_ALL,
        .mode = boot_mode, .uptime_ms = now, .value = camera.frames_received_total - received,
        .auxiliary = vision.processed - processed, .demand_ns = vision.decode_errors - errors});
    valid = echo.valid;
    missing = echo.missing;
    received = camera.frames_received_total;
    processed = vision.processed;
    errors = vision.decode_errors;
}

static void logger_task(void *context)
{
    (void)context;
    esp_err_t error = mount_log();
    xSemaphoreTake(data_lock, portMAX_DELAY);
    if (error == ESP_OK && !restore_model()) error = ESP_ERR_INVALID_STATE;
    xSemaphoreGive(data_lock);
    atomic_store(&storage_error, error);
    if (error != ESP_OK) {
        vTaskDelete(NULL);
        return;
    }

    evidence_start(DATA_ROOT, session);
    analytics_emit((analytics_event_t){.kind = EVENT_SESSION, .mode = boot_mode, .approach = ANALYTICS_ALL,
        .uptime_ms = now_ms(), .value = MODEL_VERSION});
    uint64_t last_index = now_ms(), last_health = last_index;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        const uint64_t now = now_ms();
        if (now - last_health >= 30000) {
            record_health();
            last_health = now;
        }
        unsigned count = 0;
        analytics_event_t event;
        while (count + 1 < BATCH_SIZE && xQueueReceive(pending, &event, 0) == pdTRUE) {
            event.session = session;
            event.reserved = RECORD_MAGIC;
            batch[count++] = event;
            if (event.kind == EVENT_VEHICLE && (event.flags & ANALYTICS_ON_RED)) {
                event.kind = EVENT_CROSSING;
                batch[count++] = event;
            }
        }
        if (!count) continue;
        atomic_store(&in_flight, count);
        xSemaphoreTake(data_lock, portMAX_DELAY);
        for (unsigned i = 0; i < count; i++) batch[i].id = model.summary.last_id + 1 + i;
        bool written = append_batch(count);
        if (written && now - last_index >= ANALYTICS_BIN_MS && save_model()) last_index = now;
        xSemaphoreGive(data_lock);
        atomic_store(&in_flight, 0);
        if (!written) {
            atomic_fetch_add(&dropped, count);
            if (atomic_load(&storage_error) == ESP_ERR_INVALID_STATE) {
                vTaskDelete(NULL);
                return;
            }
        }
        atomic_store(&storage_error, written ? ESP_OK : ESP_FAIL);
    }
}

void analytics_start(traffic_mode_t mode)
{
    boot_mode = mode;
    data_lock = xSemaphoreCreateMutex();
    if (data_lock) pending = xQueueCreate(128, sizeof(analytics_event_t));
    if (!pending || xTaskCreate(logger_task, "traffic_analytics", 6144, NULL, 2, NULL) != pdPASS) {
        if (pending) vQueueDelete(pending);
        pending = NULL;
        atomic_store(&storage_error, ESP_ERR_NO_MEM);
    }
}

analytics_status_t analytics_status(void)
{
    analytics_status_t status = {
        .error = atomic_load(&storage_error),
        .pending = (pending ? uxQueueMessagesWaiting(pending) : 0) + atomic_load(&in_flight),
        .dropped = atomic_load(&dropped),
    };
    portENTER_CRITICAL(&clock_lock);
    status.clock_synced = utc_offset != 0;
    portEXIT_CRITICAL(&clock_lock);
    if (data_lock && xSemaphoreTake(data_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        status.session = session;
        status.first_id = older.first_id ? older.first_id : current.first_id;
        status.last_id = current.last_id ? current.last_id : older.last_id;
        status.summary = model.summary;
        xSemaphoreGive(data_lock);
    } else if (data_lock) {
        status.error = ESP_ERR_TIMEOUT;
    }
    return status;
}

unsigned analytics_read_events(uint32_t first, analytics_event_t *events, unsigned capacity)
{
    if (!data_lock || xSemaphoreTake(data_lock, pdMS_TO_TICKS(300)) != pdTRUE) return 0;
    const unsigned count = read_segment(first <= older.last_id ? &older : &current, first, events, capacity);
    xSemaphoreGive(data_lock);
    return count;
}

analytics_bin_t analytics_read_bin(uint32_t slot)
{
    analytics_bin_t result = {0};
    if (data_lock && xSemaphoreTake(data_lock, pdMS_TO_TICKS(100)) == pdTRUE) {
        const analytics_bin_t bin = model.bins[slot % ANALYTICS_BINS];
        if (bin.slot == slot) result = bin;
        xSemaphoreGive(data_lock);
    }
    return result;
}
