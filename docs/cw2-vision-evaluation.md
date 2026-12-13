# CW2 draft section — Vision workload and UVC recovery

## Experimental setup

The ESP32-S3 acquired 480 × 320 MJPEG from a USB UVC camera. The vision task copied the latest JPEG into a private PSRAM buffer, decoded it at one quarter of the source dimensions to 120 × 80 RGB, and prepared a 96 × 96 grayscale input. The region of interest was resized with padding to preserve its aspect ratio. The traffic controller ran separately and derived demand from the ultrasonic detector and the approach buttons. Model inference and visual traffic-demand estimation are future work. [Vision implementation](../main/vision.c) · [Traffic inputs](../main/app.c)

On one prototype, the benchmark held one viewer connection open and measured three approximately 60-second windows per condition, alternating which condition ran first in successive pairs. With vision paused, the UVC camera and MJPEG server continued running, and the vision buffers remained allocated. The script calculated stream FPS from the number of completed MJPEG frames sent during each window. Stage times are means weighted by the number of successfully processed frames in each active window. [Benchmark method](../tests/vision_benchmark.py) · [Raw results](../tests/results/vision_benchmark_60s.json)

## Results

| Pair | MJPEG FPS, vision paused | MJPEG FPS, vision active | Vision FPS | Processed / skipped | Decode errors |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 5.08 | 5.29 | 4.35 | 261 / 80 | 0 |
| 2 | 4.85 | 5.51 | 4.38 | 263 / 90 | 0 |
| 3 | 5.40 | 5.56 | 4.46 | 268 / 95 | 0 |

Mean MJPEG throughput across the three windows was 5.11 FPS with vision paused and 5.45 FPS with vision active. We observed no reduction in MJPEG throughput with vision active in these three pairs. The ranges overlapped, and the experiment used one device and one viewer, so the measurements support a descriptive comparison under the tested conditions. Vision processed 792 frames and skipped 265 between selected frames while reading the latest available JPEG. These skips represent frames bypassed by the vision consumer. [Raw results](../tests/results/vision_benchmark_60s.json)

| Stage | Weighted mean per processed frame |
| --- | ---: |
| Copy JPEG | 1.4 ms |
| Decode JPEG | 159.1 ms |
| Prepare ROI | 2.3 ms |
| Complete pipeline | 162.8 ms |

JPEG decoding accounted for approximately 97.7% of the total pipeline time. During active vision, the largest free blocks sampled at the ends of the windows were 108–112 KiB in internal RAM and 3.56 MiB in PSRAM. These are end-of-window snapshots. [Raw results](../tests/results/vision_benchmark_60s.json)

## Fault recovery

When the test firmware withheld frames for 4.5 s while keeping the camera connected, the watchdog logged a timeout and reopened the stream. A separate physical disconnect/reconnect test recovered 480 × 320 video without a board reboot. Traffic status samples recorded phase transitions during both checks. These tests document recovery in two observed cases. GPIO transition timing during each fault and reliability over repeated faults require further measurements. [UVC test record](../tests/results/uvc_recovery.md)

## Revalidation of the tagged baseline

A clean build of `v0.2-vision-baseline` with ESP-IDF 6.1.1 and fault injection disabled was flashed onto the prototype. The dashboard responded, an HTTP client decoded camera frames, and vision processed frames concurrently in adaptive mode. After a physical USB-OTG disconnect and reconnect, the HTTP client again decoded frames at 480 × 320. In a separate step of the same session, pressing the physical emergency button while East–West was green triggered the priority sequence. The controller recorded 3,000 ms from the request to North–South green. The current UVC session gained 18 frames and vision prepared 14 more frames between the sampled request and grant. The timing is from firmware telemetry. [Validation snapshots](../tests/results/cw2_stable_validation.json)

## Decoder follow-up

Inspecting 16 consecutive live JPEG headers showed baseline sequential JPEG (SOF0), 480 × 320, sampling factors 2×2/1×1/1×1 consistent with 4:2:0, and Huffman tables before the first scan in every sampled frame. Payload sizes ranged from 13,216 to 26,692 bytes. The sample recorded header metadata and byte counts locally. [JPEG header sample](../tests/results/jpeg_header_sample.json)

The firmware selects the smallest advertised MJPEG frame by area for the selected UVC stream. Confirm the descriptor list before treating 320 × 240 as a native camera mode. A smaller JPEG generated offline can test decoder scaling with source size, while only a camera-negotiated mode can establish the effect on UVC and MJPEG throughput. [Frame selection](../main/test_camera.c)

The initial candidate comparison focused on `esp_jpeg` and `esp_new_jpeg` on the same ESP32-S3. The vendor reports 13.42 decoded FPS for 480 × 320 4:2:0 with RGB565 little-endian output in its own benchmark, which provides a candidate for testing. The vendor result uses a different output format and benchmark workload from this project. [Espressif decoder benchmark and alignment guidance](https://components.espressif.com/components/espressif/esp_new_jpeg/versions/1.0.2/readme)

### Controlled decoder microbenchmark

An independent test firmware decoded one fixed synthetic 480 × 320 baseline 4:2:0 JPEG on the ESP32-S3. It changed the decoder at the same 120 × 80 RGB888 output size, then changed the output size using `esp_jpeg` alone. All cases used an aligned PSRAM output buffer and attempted 24 timed decodes after a warm-up. FPS is derived from decode-call time. Quality is luma PSNR against a 120 × 80 BOX-reduced Pillow reference, with bilinear expansion of the 60 × 40 output to the common comparison grid. RAM figures are the largest free blocks sampled while the case buffers were allocated. [Test method](../tests/jpeg_decoder/README.md) · [Measured results](../tests/results/jpeg_decoder_microbenchmark.json)

| Decoder | Output | Mean decode | Decoder FPS | Errors / attempts | Luma PSNR | Internal / PSRAM largest free block |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `esp_jpeg` 1.3.2 | 120 × 80, 1/4 | 137.65 ms | 7.27 | 0 / 24 | 45.86 dB | 280 KiB / 7.88 MiB |
| `esp_new_jpeg` 1.0.2 | 120 × 80, 1/4 | 27.97 ms | 35.76 | 0 / 24 | 24.23 dB | 272 KiB / 7.88 MiB |
| `esp_jpeg` 1.3.2 | 60 × 40, 1/8 | 69.66 ms | 14.36 | 0 / 24 | 27.42 dB | 280 KiB / 7.88 MiB |

At 1/4 scale, `esp_new_jpeg` completed each decode in roughly one fifth of the baseline time and produced lower luma fidelity against the selected reference. Within `esp_jpeg`, 1/8 scale roughly halved decode time and discarded spatial detail. The RAM measurements describe the isolated test firmware. The performance and quality measurements cover one synthetic JPEG. Evaluating representative camera scenes and concurrent UVC and MJPEG operation would establish whether either candidate is suitable for integration. The normal firmware retains the tagged baseline decoder.
