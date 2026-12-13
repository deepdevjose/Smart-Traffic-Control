#include "violation_evidence.h"
#include "diagnostics.h"
#include "traffic_analytics.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_heap_caps.h"
#include "esp_jpeg_enc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "jpeg_decoder.h"

enum {
    EVIDENCE_QUOTA = 768 * 1024,
    IMAGE_WIDTH = 240,
    IMAGE_HEIGHT = 160,
    IMAGE_BYTES = IMAGE_WIDTH * IMAGE_HEIGHT * 3,
    JPEG_SCRATCH_BYTES = 8 * 1024,
    FILE_MAGIC = 0x45564431,
};

typedef struct {
    uint64_t event_ms, event_utc_ms;
    uint32_t magic, session, size;
    int32_t frame_offset_ms;
} evidence_file_t;

typedef struct {
    uint64_t event_ms, utc_ms;
    uint32_t red_period;
} capture_request_t;

typedef struct {
    uint8_t *source, *rgb, *output;
    void *scratch;
} codec_buffers_t;

static const char *const TAG = "evidence";
static SemaphoreHandle_t catalog_lock;
static QueueHandle_t requests;
static evidence_file_t catalog[EVIDENCE_FILE_LIMIT];
static char directory[32], temporary[56];
static unsigned count;
static size_t used_bytes;
static uint32_t current_session;
static atomic_bool capture_ready;
static atomic_bool catalog_loaded;
static atomic_uint revision;
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
static atomic_uint benchmark_saved;
#endif

static uint64_t utc_now(void)
{
    return analytics_utc_at(esp_timer_get_time() / 1000);
}

static void file_name(char *path, size_t size, evidence_key_t key)
{
    snprintf(path, size, "%s/%" PRIu32 "-%" PRIu64 ".bin", directory, key.session, key.event_ms);
}

static evidence_key_t file_key(const evidence_file_t *entry)
{
    return (evidence_key_t){.session = entry->session, .event_ms = entry->event_ms};
}

static unsigned find(evidence_key_t key)
{
    for (unsigned i = 0; i < count; i++) {
        if (catalog[i].session == key.session && catalog[i].event_ms == key.event_ms) return i;
    }
    return count;
}

static bool remove_file(unsigned index)
{
    char path[80];
    file_name(path, sizeof(path), file_key(&catalog[index]));
    if (unlink(path) != 0 && errno != ENOENT) return false;
    used_bytes -= catalog[index].size;
    catalog[index] = catalog[--count];
    atomic_fetch_add(&revision, 1);
    return true;
}

static void expire_files(uint64_t now)
{
    for (unsigned i = 0; i < count;) {
        if (!evidence_expired(now, catalog[i].event_utc_ms) || !remove_file(i)) i++;
    }
}

static bool make_space(size_t size)
{
    while (count == EVIDENCE_FILE_LIMIT || used_bytes + size > EVIDENCE_QUOTA) {
        unsigned oldest = 0;
        for (unsigned i = 1; i < count; i++) {
            if (catalog[i].event_utc_ms < catalog[oldest].event_utc_ms) oldest = i;
        }
        if (!remove_file(oldest)) return false;
    }
    return true;
}

static bool store_photo(evidence_file_t entry, const uint8_t *photo)
{
    const uint64_t now = utc_now();
    if (!evidence_visible(now, entry.event_utc_ms)) return false;
    char final[80];
    file_name(final, sizeof(final), file_key(&entry));
    xSemaphoreTake(catalog_lock, portMAX_DELAY);
    expire_files(now);
    if (find(file_key(&entry)) < count || !make_space(entry.size)) {
        xSemaphoreGive(catalog_lock);
        return false;
    }

    const int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    bool saved = false;
    if (fd >= 0) {
        saved = write(fd, &entry, sizeof(entry)) == sizeof(entry) &&
            write(fd, photo, entry.size) == (ssize_t)entry.size && fsync(fd) == 0;
        if (close(fd) != 0) saved = false;
        if (saved) saved = rename(temporary, final) == 0;
    }
    if (saved) {
        catalog[count++] = entry;
        used_bytes += entry.size;
        atomic_fetch_add(&revision, 1);
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
        atomic_fetch_add(&benchmark_saved, 1);
#endif
    } else {
        unlink(temporary);
    }
    xSemaphoreGive(catalog_lock);
    return saved;
}

static void load_catalog(void)
{
    unlink(temporary);
    DIR *dir = opendir(directory);
    if (!dir) return;
    const struct dirent *item;
    while ((item = readdir(dir))) {
        uint32_t session;
        uint64_t event_ms;
        int end = 0;
        if (sscanf(item->d_name, "%" SCNu32 "-%" SCNu64 ".bin%n", &session, &event_ms, &end) != 2 ||
            !end || item->d_name[end]) continue;

        char path[80];
        file_name(path, sizeof(path), (evidence_key_t){.session = session, .event_ms = event_ms});
        const int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        evidence_file_t entry;
        struct stat st;
        const bool valid = read(fd, &entry, sizeof(entry)) == sizeof(entry) && fstat(fd, &st) == 0 &&
            entry.magic == FILE_MAGIC && entry.session == session && entry.event_ms == event_ms &&
            entry.event_utc_ms && entry.size && entry.size <= EVIDENCE_MAX_BYTES &&
            st.st_size == (off_t)(sizeof(entry) + entry.size);
        close(fd);
        if (valid && make_space(entry.size)) {
            catalog[count++] = entry;
            used_bytes += entry.size;
        }
    }
    closedir(dir);
}

static size_t compress_photo(const codec_buffers_t *buffers, size_t source_size)
{
    esp_jpeg_image_cfg_t config = {
        .indata = buffers->source, .indata_size = source_size, .outbuf = buffers->rgb,
        .outbuf_size = IMAGE_BYTES, .out_format = JPEG_IMAGE_FORMAT_RGB888,
        .advanced = {.working_buffer = buffers->scratch, .working_buffer_size = JPEG_SCRATCH_BYTES},
    };
    esp_jpeg_image_output_t decoded;
    if (esp_jpeg_get_image_info(&config, &decoded) != ESP_OK) return 0;
    const unsigned source_width = decoded.width, source_height = decoded.height;
    const struct {
        esp_jpeg_image_scale_t scale;
        unsigned divisor;
    } scales[] = {{JPEG_IMAGE_SCALE_1_2, 2}, {JPEG_IMAGE_SCALE_1_4, 4}, {JPEG_IMAGE_SCALE_1_8, 8}};
    for (unsigned i = 0; i < sizeof(scales) / sizeof(scales[0]); i++) {
        const unsigned width = source_width / scales[i].divisor;
        const unsigned height = source_height / scales[i].divisor;
        if (!width || !height || width > IMAGE_WIDTH || height > IMAGE_HEIGHT) continue;
        config.out_scale = scales[i].scale;
        config.priv.read = 0;
        if (esp_jpeg_decode(&config, &decoded) != ESP_OK) continue;
        jpeg_enc_config_t encoder_config = DEFAULT_JPEG_ENC_CONFIG();
        encoder_config.width = decoded.width;
        encoder_config.height = decoded.height;
        encoder_config.src_type = JPEG_PIXEL_FORMAT_RGB888;
        encoder_config.quality = 65;
        jpeg_enc_handle_t encoder = NULL;
        if (jpeg_enc_open(&encoder_config, &encoder) != JPEG_ERR_OK) continue;
        int size = 0;
        const int input_bytes = decoded.width * decoded.height * 3;
        jpeg_error_t error = jpeg_enc_process(encoder, buffers->rgb, input_bytes,
                                             buffers->output, EVIDENCE_MAX_BYTES, &size);
        if ((error != JPEG_ERR_OK || size <= 0 || size > EVIDENCE_MAX_BYTES) &&
            jpeg_enc_set_quality(encoder, 45) == JPEG_ERR_OK) {
            error = jpeg_enc_process(encoder, buffers->rgb, input_bytes,
                                     buffers->output, EVIDENCE_MAX_BYTES, &size);
        }
        jpeg_enc_close(encoder);
        if (error == JPEG_ERR_OK && size > 0 && size <= EVIDENCE_MAX_BYTES) return size;
    }
    return 0;
}

static void capture_photo(const codec_buffers_t *buffers, capture_request_t request)
{
    uint64_t frame_ms = 0;
    size_t source_size = 0;
    while (esp_timer_get_time() / 1000 <= request.event_ms + EVIDENCE_FRAME_WINDOW_MS) {
        source_size = camera_copy_red_jpeg(buffers->source, request.red_period, &frame_ms);
        if (source_size && evidence_frame_matches(frame_ms, request.event_ms)) break;
        source_size = 0;
        vTaskDelay(pdMS_TO_TICKS(25));
    }
    if (!source_size) return;
    const size_t size = compress_photo(buffers, source_size);
    if (!size) {
        ESP_LOGW(TAG, "Could not compress a frame within the evidence limit");
        return;
    }
    const evidence_file_t entry = {
        .magic = FILE_MAGIC, .session = current_session, .event_ms = request.event_ms,
        .event_utc_ms = request.utc_ms, .size = size, .frame_offset_ms = (int32_t)((int64_t)frame_ms - (int64_t)request.event_ms),
    };
    if (!store_photo(entry, buffers->output)) ESP_LOGW(TAG, "Could not store the crossing snapshot");
}

static void evidence_task(void *context)
{
    (void)context;
    xSemaphoreTake(catalog_lock, portMAX_DELAY);
    load_catalog();
    xSemaphoreGive(catalog_lock);
    atomic_store(&catalog_loaded, true);
    atomic_fetch_add(&revision, 1);
    const uint32_t psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    codec_buffers_t buffers = {
        .source = heap_caps_malloc(CAMERA_JPEG_CAPACITY, psram),
        .rgb = heap_caps_aligned_alloc(16, IMAGE_BYTES, psram),
        .output = heap_caps_malloc(EVIDENCE_MAX_BYTES, psram),
        .scratch = heap_caps_malloc(JPEG_SCRATCH_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
    };
    const bool ready = buffers.source && buffers.rgb && buffers.output && buffers.scratch;
    if (!ready) {
        ESP_LOGW(TAG, "Crossing snapshot capture unavailable: JPEG workspace allocation failed");
        free(buffers.source);
        free(buffers.rgb);
        free(buffers.output);
        free(buffers.scratch);
    }
    atomic_store(&capture_ready, ready);
    for (;;) {
        capture_request_t request;
        if (xQueueReceive(requests, &request, pdMS_TO_TICKS(5000)) == pdTRUE) {
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
            if (!request.red_period) {
                xSemaphoreTake(catalog_lock, portMAX_DELAY);
                while (count && remove_file(count - 1)) {}
                puts(count ? "EVIDENCE_BENCH_CLEAN_ERROR" : "EVIDENCE_BENCH_CLEAN");
                xSemaphoreGive(catalog_lock);
                continue;
            }
#endif
            if (ready) capture_photo(&buffers, request);
        }
        const uint64_t now = utc_now();
        if (now) {
            xSemaphoreTake(catalog_lock, portMAX_DELAY);
            expire_files(now);
            xSemaphoreGive(catalog_lock);
        }
    }
}

void evidence_start(const char *root, uint32_t session)
{
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
    snprintf(directory, sizeof(directory), "%s/evidence_bench", root);
#else
    snprintf(directory, sizeof(directory), "%s/evidence", root);
#endif
    snprintf(temporary, sizeof(temporary), "%s/photo.tmp", directory);
    const int created = mkdir(directory, 0755);
    if (created != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "Could not create the evidence directory");
        return;
    }
#ifdef SMART_TRAFFIC_TEST_EVIDENCE
    current_session = 0;
    (void)session;
#else
    current_session = session;
#endif
    catalog_lock = xSemaphoreCreateMutex();
    requests = xQueueCreate(8, sizeof(capture_request_t));
    if (!catalog_lock || !requests ||
        xTaskCreate(evidence_task, "traffic_evidence", 5120, NULL, 2, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Crossing snapshots could not start");
    }
}

void evidence_request(uint64_t event_ms, uint64_t utc_ms, uint32_t red_period)
{
    if (!atomic_load(&capture_ready) || !utc_ms || !red_period) return;
    const capture_request_t request = {.event_ms = event_ms, .utc_ms = utc_ms, .red_period = red_period};
    xQueueSend(requests, &request, 0);
}

#ifdef SMART_TRAFFIC_TEST_EVIDENCE
uint32_t evidence_bench_saved(void)
{
    return atomic_load(&benchmark_saved);
}

bool evidence_bench_clear(void)
{
    const capture_request_t cleanup = {0};
    return atomic_load(&catalog_loaded) && xQueueSend(requests, &cleanup, 0) == pdTRUE;
}
#endif

uint32_t evidence_revision(void)
{
    return atomic_load(&revision);
}

int evidence_list(evidence_snapshot_t snapshots[EVIDENCE_FILE_LIMIT])
{
    const uint64_t now = utc_now();
    if (!now || !atomic_load(&catalog_loaded)) return 0;
    if (xSemaphoreTake(catalog_lock, pdMS_TO_TICKS(150)) != pdTRUE) return -1;
    int length = 0;
    for (unsigned i = 0; i < count; i++) {
        const evidence_file_t *entry = &catalog[i];
        if (entry->session && evidence_visible(now, entry->event_utc_ms)) {
            snapshots[length++] = (evidence_snapshot_t){
                .key = file_key(entry), .utc_ms = entry->event_utc_ms,
            };
        }
    }
    xSemaphoreGive(catalog_lock);
    return length;
}

bool evidence_available(evidence_key_t key)
{
    const uint64_t now = utc_now();
    if (!now || !atomic_load(&catalog_loaded) ||
        xSemaphoreTake(catalog_lock, pdMS_TO_TICKS(30)) != pdTRUE) return false;
    const unsigned index = find(key);
    const bool available = index < count && evidence_visible(now, catalog[index].event_utc_ms);
    xSemaphoreGive(catalog_lock);
    return available;
}

size_t evidence_read_jpeg(evidence_key_t key, uint8_t buffer[EVIDENCE_MAX_BYTES], int32_t *frame_offset_ms)
{
    if (!atomic_load(&catalog_loaded) || xSemaphoreTake(catalog_lock, pdMS_TO_TICKS(150)) != pdTRUE) return 0;
    size_t size = 0;
    const unsigned index = find(key);
    if (index < count && evidence_visible(utc_now(), catalog[index].event_utc_ms)) {
        const evidence_file_t entry = catalog[index];
        char path[80];
        file_name(path, sizeof(path), key);
        const int fd = open(path, O_RDONLY);
        if (fd >= 0) {
            if (lseek(fd, sizeof(entry), SEEK_SET) >= 0 &&
                read(fd, buffer, entry.size) == (ssize_t)entry.size &&
                evidence_visible(utc_now(), entry.event_utc_ms)) {
                size = entry.size;
                *frame_offset_ms = entry.frame_offset_ms;
            }
            close(fd);
        }
    }
    xSemaphoreGive(catalog_lock);
    return size;
}
