# Red-light snapshot validation

## ESP32-S3 integration check

Event 1574 was recorded by the HC-SR04 on the North–South approach during a red period. The ESP32 used USB UVC acquisition, JPEG decoding and recompression, LittleFS storage, and the dashboard's HTTP service. The journal row was re-exported to recover its original identifiers and timestamps.

| Field | Recorded result |
| --- | --- |
| Event ID | 1574 |
| Analytics session | 5 |
| North–South red-period ID | 3 |
| Event timestamp, UTC | 2026-12-13 11:44:28.608Z (`1797162268608` ms) |
| Frame timestamp, UTC | 2026-12-13 11:44:28.654Z (`1797162268654` ms) |
| Event and frame uptime | 40,582 ms and 40,628 ms |
| Frame offset | +46 ms from `X-Frame-Offset-Ms`. The frame time is derived from the event time and this offset. |
| JPEG dimensions and file size | 240 × 160 pixels, 3,781 bytes |
| Request | `GET /api/analytics?view=evidence&id=1574` |
| HTTP before reboot | 200, `Content-Type: image/jpeg`, `Cache-Control: no-store` |
| HTTP after reboot and UTC resynchronization | 200, same content type, cache directive, size and offset |
| SHA-256 before reboot | `144bd39b4b279c0b381b2603aedf5e8575c9eb8fe221c4be4c719dbc9f548993` |
| SHA-256 after reboot | `144bd39b4b279c0b381b2603aedf5e8575c9eb8fe221c4be4c719dbc9f548993` |
| Recovery | Pass. The persisted event linked to the same JPEG after reboot. |

The first run decoded the downloaded JPEG to verify dimensions, checked the linked CSV row, and confirmed HTTP 404 for an unknown event ID. The response and JPEG were checked again after a hardware reset and browser-clock resynchronization. The photo was later unavailable while the event row remained and newer photos occupied the bounded catalog. This record retains the digest and metadata.

To reproduce the check on the prototype, connect a UVC camera, open the dashboard to synchronize UTC, and move a target through the HC-SR04 detection zone during North–South red. Wait for the journal batch, then find the event under **Analytics → Recent events**. Replace the ID below with the current event ID. Run the commands before and after reboot and UTC resynchronization, changing the output suffix to `after` for the second download.

```sh
id=1574
curl --fail --silent --show-error -D before.headers \
  "http://192.168.4.1/api/analytics?view=evidence&id=$id" -o before.jpg
sha256sum before.jpg
wc -c < before.jpg
```

The host policy test exercises the exact 24-hour and ±500 ms thresholds. The integration check used a reboot within the retention period.

## Concurrent workload benchmark

Build the test variant with ESP-IDF 6.1.1, keep the USB camera connected, and connect the workstation to the ESP32 access point. Close other MJPEG viewers before running the script. The script needs Python with `pyserial` and access to the programming port.

```sh
idf.py -B build/evidence-bench -D SMART_TRAFFIC_TEST_EVIDENCE=ON \
  -D SMART_TRAFFIC_TEST_UVC_STALL=OFF -p /dev/ttyUSB0 app-flash
python tests/violation_evidence_benchmark.py --seconds 30 --repeats 3 \
  --output /tmp/violation_evidence_benchmark.json
idf.py -D SMART_TRAFFIC_TEST_EVIDENCE=OFF -D SMART_TRAFFIC_TEST_UVC_STALL=OFF \
  -p /dev/ttyUSB0 app-flash
```

One MJPEG client remains connected, with plate recognition, adaptive timing, and the analytics journal active throughout. In the loaded intervals, UART requests the same capture, JPEG encoding, and LittleFS write path as the production firmware. The script only requests a capture when North–South is red. The test firmware keeps the synthetic photos in a dedicated LittleFS directory and the script clears those photos after the run. Simulated capture requests create no crossing rows in the journal. The idle intervals use the same test firmware and allocate the same capture workspace.

The phase metric is the maximum lateness of a scheduled FSM transition relative to its deadline within each interval. The memory values are the lowest sampled free heap and smallest sampled largest contiguous block within each interval.

The [raw benchmark JSON](violation_evidence_benchmark.json) contains three paired 30-second intervals per condition from one ESP32-S3 and one UVC camera. Frame rates in the table use the total frame count divided by the total elapsed time for each condition.

| Metric | Idle snapshot task | Snapshot requests |
| --- | ---: | ---: |
| UVC input FPS | 5.67 | 5.83 |
| MJPEG output FPS | 5.15 | 5.35 |
| Plate-processing FPS | 2.94 | 2.81 |
| Maximum scheduled transition lateness | 11 ms | 10 ms |
| Lowest sampled internal free heap | 118,119 B | 100,463 B |
| Smallest sampled largest internal block | 38,912 B | 31,744 B |
| Lowest sampled PSRAM free heap | 3,198,972 B | 3,198,972 B |
| Largest PSRAM free block at sampled minimum | 3,145,728 B | 3,145,728 B |
| Vision JPEG decode errors | 0 | 0 |
| Photos stored / requests sent | 0 / 0 | 29 / 31 |

The MJPEG rate rose in one pair and fell in the other two. The pooled plate-processing rate fell by 0.13 FPS, and the lowest sampled internal heap fell by about 17.2 KiB. Two synthetic requests had no recorded JPEG write. The benchmark counted successful writes and did not identify the cause of individual missed requests. These measurements describe the tested scene and capture schedule.
