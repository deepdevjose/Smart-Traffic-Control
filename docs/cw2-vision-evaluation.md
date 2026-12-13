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

## Next experiment

Inspecting 16 consecutive live JPEG headers showed baseline sequential JPEG (SOF0), 480 × 320, sampling factors 2×2/1×1/1×1 consistent with 4:2:0, and Huffman tables before the first scan in every sampled frame. Payload sizes ranged from 13,216 to 26,692 bytes. The sample recorded header metadata and byte counts locally. [JPEG header sample](../tests/results/jpeg_header_sample.json)

The firmware selects the smallest advertised MJPEG frame by area for the selected UVC stream. Confirm the descriptor list before treating 320 × 240 as a native camera mode. A smaller JPEG generated offline can test decoder scaling with source size, while only a camera-negotiated mode can establish the effect on UVC and MJPEG throughput. [Frame selection](../main/test_camera.c)

Compare the current `esp_jpeg` backend and `esp_new_jpeg` on the same JPEG fixtures on the ESP32-S3. The vendor reports 13.42 decoded FPS for 480 × 320 4:2:0 with RGB565 little-endian output in its own benchmark, which provides a candidate for testing. The current pipeline uses quarter-scale RGB888 in PSRAM, so compare equivalent output dimensions and luminance quality before drawing a performance conclusion. Test 16-byte-aligned buffers for the alternative decoder and measure the largest free blocks along with decode latency. Test quarter-scale versus eighth-scale output separately while holding source JPEG size constant. First establish these tradeoffs, then benchmark a quantized occupancy or density model with the traffic controller continuing independently. [Espressif decoder benchmark and alignment guidance](https://components.espressif.com/components/espressif/esp_new_jpeg/versions/1.0.2/readme)
