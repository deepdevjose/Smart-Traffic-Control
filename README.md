# Smart Traffic Control

Firmware for the IOT214TC CW2 prototype. The physical traffic signal represents North–South. The TFT display and HTTP dashboard also show the virtual East–West signal.

## Operation

- **Adaptive mode.** Start the controller with all buttons released. The two approaches alternate green phases. At the start of each turn, the controller assigns `min(15, 5 + 2 × arrivals)` seconds of green and clears that approach's accumulated demand. Each handover includes 2 seconds of yellow and 1 second with both signals red.
- **Fixed mode.** Hold East–West while restarting and release it when the TFT updates. Each normal green phase lasts 10 seconds. Use the same arrival pattern to compare both modes.
- **Bench mode.** Hold North–South and East–West while restarting. The dashboard offers output tests for the individual peripherals.

The HC-SR04 counts physical North–South arrivals. The North–South and East–West buttons add simulated demand to their respective approaches. The TFT shows both signal heads and their current colors, the countdown and emergency priority state, physical detections (`VEH`), and simulated East–West arrivals (`SIM`).

The emergency button requests North–South priority and activates the buzzer. When East–West has green, it goes through yellow and an all-red interval before North–South receives priority green. When North–South already has green, the controller keeps it green for at least 10 seconds from the request. Fixed mode also responds to emergencies. `GET /api/status` reports the delay until priority green and the maximum delay for a scheduled transition.

## Simulate the controller

```sh
cc -std=c11 -Wall -Wextra -Werror -Imain main/traffic.c tests/traffic_scenarios.c -o /tmp/smart-traffic-scenarios
/tmp/smart-traffic-scenarios
```

The scenarios cover low and high demand, fixed mode, and emergency requests during different phases. The simulation runs the same state machine as the ESP32.

## Flash the firmware

Activate an ESP-IDF 6.1 or later environment. The firmware was built and verified with ESP-IDF 6.1.1.

```sh
idf.py -D SMART_TRAFFIC_TEST_UVC_STALL=OFF build
idf.py -p /dev/ttyUSB0 flash monitor
```

The serial monitor runs at 115200 bps. Send `?` for a JSON status snapshot. In bench mode, `l`, `b`, and `t` test the traffic signal, buzzer, and TFT display, respectively.

## Open the dashboard

Connect a phone or computer to **Smart-Traffic-Lab** using the bench password configured in [`main/web.c`](main/web.c), then open [http://192.168.4.1/](http://192.168.4.1/). The published default is intended for the isolated demonstration network. Configure a private password for other deployments. Keep the connection if the device reports that the network has no internet access. The JSON status is available at `GET /api/status`. **Live camera** plays the [ESP32 MJPEG stream](http://192.168.4.1:81/stream) alongside camera statistics. The **Overview** shows both signals, the phase countdown, vehicle detections, and North–South red-light events. Open **Diagnostics** for peripheral readings and bench-mode tests. The stream supports one viewer at a time. Select **Pause video** or open **Diagnostics** to release the connection.

## North–South red-light demo

Aim the HC-SR04 across the lane immediately after the North–South stop line. The lane layout sets the monitored direction, from North to South. To demonstrate a crossing, move an object from outside the detection zone to about 10–20 cm from the sensor while the signal is red. Two consecutive near readings in the same red period record one event. Move the object beyond 25 cm to clear the sensor before the next pass. The dashboard shows the event time and direction.

The live camera uses character templates to read demonstration plates independently of the crossing counter. Show the [printable ABC123 plate](docs/test-plate-ABC123.pdf) or a white card with three uppercase letters and three digits written in thick black marker. Face the card toward the camera and keep it level with all six characters in view. A `?` marks an uncertain character. Plate text is displayed on the video and stays out of the crossing history.

```sh
python tools/make_test_plate.py XYZ789 --output /tmp/XYZ789.svg
```

`GET /api/violations` provides the recent ultrasonic events and the separate current plate reading in `live`. The bounding box uses `[left, top, right, bottom]` in thousandths of the image dimensions. `GET /api/vision` reports the most recent plate-processing time as `plate_us`. Earlier CW2 benchmark files describe the build tested before the plate extension.

To replay the template-matching and crossing checks on a workstation with a C compiler and Pillow:

```sh
python tests/plate_fixtures.py /tmp/stc-plate-fixtures
cc -std=c11 -Wall -Wextra -Werror -Imain main/plate.c tests/plate_recognition_test.c -o /tmp/stc-plate-tests
cc -std=c11 -Wall -Wextra -Werror -Imain main/ultrasonic_passage.c tests/ultrasonic_passage_test.c -o /tmp/stc-passage-tests
/tmp/stc-passage-tests
cd /tmp/stc-plate-fixtures
/tmp/stc-plate-tests plate-0.rgb ABC123 plate-1.rgb XYZ789 plate-2.rgb MWQ086 plate-3.rgb OEI582 plate-4.rgb TYU609 plate-5.rgb ABC123 plate-6.rgb - \
  plate-7.rgb '?' plate-7-half.rgb ABC123 plate-8.rgb ABC123 plate-9.rgb '?'
```


## Traffic history and ESP32 memory

Internal RAM holds the live traffic history, and the camera uses PSRAM for its larger JPEG and image-processing buffers. A background task saves the accumulated totals, the latest eight vehicle passages, and the latest eight red-light crossings as one versioned record in the NVS flash partition. It checks for new events every 15 seconds and writes only when the record has changed. Data collected since the last successful checkpoint can be lost if power is removed.

The dashboard shows **Saving to flash** while there are changes in RAM and **Saved to flash** after the checkpoint. The **Diagnostics** tab shows the saved counts and the checkpoint payload size. Wait for **Saved to flash**, restart the ESP32, then reopen the dashboard to verify that both totals and histories were restored. Older entries show their session and elapsed time from that session's boot. The total used by the adaptive controller continues to use arrivals observed in the current session.

The ESP32's cache speeds up memory access. The NVS partition in flash provides persistence. [Espressif NVS documentation](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32s3/api-reference/storage/nvs_flash.html)

## Traffic analytics

Open **Analytics** to compare physical North–South detections and possible red-light violations by 15-minute interval, hour, or day. The view shows separate volume bars and violation trends, an interval frequency histogram, and a cumulative frequency curve. **Live data** uses the ESP32 journal. **Illustrative** previews the four charts using an example dataset.

The view shows the highest observed hour, compares high and low demand when enough coverage is available, and reports timing and demand separately for adaptive and fixed mode. Button arrivals stay labelled as simulated. The violation rate divides possible violations by physical detections with a known signal state in the same period. Measuring completed intersection throughput would require another observation point.

The browser provides a UTC time anchor once per boot. The controller continues using monotonic time. Events recorded before the anchor keep their session and elapsed time and stay out of clock-based aggregates. The dashboard uses the browser time zone. Older NVS vehicle and crossing totals remain visible on **Overview**. **Analytics** starts with events from the new journal, whose raw data can be downloaded with **Export events CSV**.

The logger queues arrivals, possible violations, simulated demand, emergency requests, responses, phase changes, and UVC changes in RAM. It writes event batches to LittleFS about every five seconds and samples reliability counters about every 30 seconds. A compact aggregate checkpoint keeps seven days of 15-minute bins, with the remaining journal replayed on startup. Two rotating 2 MiB segments retain recent raw events. A reset can lose queued events that have yet to reach flash. CSV includes the session, UTC milliseconds when available, approach, signal state, and evidence fields.

Open the dashboard after startup to synchronize the clock for camera evidence. For each possible North–South crossing, a separate task can save one frame from the same red period within 500 ms of the detection. It resizes the frame to at most 240 × 160 pixels and recompresses it to a JPEG of at most 24 KiB. Select **Analytics → Evidence** for all retained snapshots. **View snapshot** opens a photo inside the dashboard and **Open image link** opens the JPEG directly. Recent events and CSV exports also link to available snapshots. The HC-SR04 and signal state determine the event. The photo shows the camera view near the detection time.

Snapshots expire 24 hours after the event. When the device starts again, clock synchronization makes unexpired images available and lets the cleanup task delete expired ones. LittleFS retains at most 48 photos and 768 KiB of JPEG data. The oldest photos are removed first when the limit is reached. The event journal remains available under its own retention policy.

The partition table keeps the existing NVS at `0x9000` and the firmware at `0x10000`. The LittleFS partition occupies 6 MiB from `0xa00000`. Use `idf.py -p /dev/ttyUSB0 flash` on the first analytics installation so the new partition table is installed. Firmware formats the analytics partition on first use only if the region is fully erased. [ESP-IDF partition tables](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32s3/api-guides/partition-tables.html)

Read the summary at `GET /api/analytics`. Use `?view=bins` for `[utc_quarter, vehicles, crossings, simulated_ns, simulated_ew, health_samples, covered_vehicles]`, `?view=events` for recent event records, or `?view=csv` for the retained journal.

## Stable CW2 baseline

The Git tag `v0.2-vision-baseline` identifies the normal firmware with adaptive control and UVC recovery. The [JPEG decoder microbenchmark](tests/jpeg_decoder/README.md) is a separate bench project.

## Vision baseline

`camera_task` manages UVC acquisition. The camera callback stores the latest JPEG in PSRAM and signals its availability. `vision_task` copies that frame to its own buffer, normally decodes it at 1/4 scale, and periodically uses 1/2 scale when it needs a clearer plate reading. It crops a lower central region and prepares a 96 × 96 luminance input with padding to preserve the aspect ratio. The notification holds one pending signal so the task can jump to the newest frame. `traffic_task` runs the state machine using its physical and simulated inputs.

`GET /api/vision` reports free internal RAM and PSRAM, the largest free block in each, JPEG copy and decode times, ROI preparation time, and total pipeline time. It includes cumulative times in microseconds, errors, processed frames, and MJPEG frames sent. The `inference_us` field remains `null` until a model is integrated.

Connect to the ESP32 network and pause the dashboard video to free the viewer slot. The benchmark keeps one stream open, compares its rate with vision paused and active, and restores the initial vision setting when it finishes.

```sh
python tests/vision_benchmark.py --seconds 60 --repeats 3
```

In the original baseline, before the fixed delay was removed, two 8-second windows with 480 × 320 video yielded 6.11 FPS with preprocessing paused and 4.85 FPS with preprocessing active. Vision prepared 19 frames at a mean of 180 ms per frame, with zero decode errors. The active window had 190,035 bytes of free internal RAM and 3,787,320 bytes of free PSRAM. Pausing keeps the buffers allocated so vision can resume with the same memory allocation.

In the [optimized benchmark](tests/results/vision_benchmark_60s.json), three pairs of 60-second windows yielded 792 processed frames, 265 skipped frames, and zero decode errors. Mean pipeline time was 162.8 ms per successful frame. JPEG copying averaged 1.4 ms, decoding 159.1 ms, and ROI preparation 2.3 ms.

UVC recovery closes the stream after a transfer error, 5 seconds without the first JPEG, or 3 seconds without a frame after streaming starts. If the camera remains enumerated, the controller retries opening it with a delay between attempts. If it disconnects, the controller waits for it to enumerate again.

The [UVC recovery test record](tests/results/uvc_recovery.md) documents frame loss and physical reconnection. The [CW2 evaluation section](docs/cw2-vision-evaluation.md) covers the methods, results, and decoder comparison.

To exercise the watchdog with the camera connected, temporarily build with `idf.py -D SMART_TRAFFIC_TEST_UVC_STALL=ON build`. That firmware drops frames for 4.5 seconds once per boot. Check for the timeout and verify that the frame counter resumes. Rebuild with `-D SMART_TRAFFIC_TEST_UVC_STALL=OFF` to restore the normal firmware.

## Bench tests

| File | Connections | Check |
| --- | --- | --- |
| [test_ultrasonic.c](main/test_ultrasonic.c) | TRIG 4, ECHO 5 | Place an object 5–15 cm away. Check the distance and verify that the count increments once per approach. Move the object beyond 25 cm and repeat. |
| [test_buttons.c](main/test_buttons.c) | Emergency 6, N–S 7, E–W 13 | Press and release one button at a time. Verify that its count increments once and the other counts stay the same. |
| [test_lamps.c](main/test_lamps.c) | Red 15, yellow 16, green 17 | Select **Test signal**. Check that the three colors light in order for one second each. |
| [test_buzzer.c](main/test_buzzer.c) | Signal 18 | Select **Test buzzer** and listen for a 300 ms beep. |
| [test_tft.c](main/test_tft.c) | RESET 8, DC 9, CS 10, MOSI 11, SCK 12 | Check the red, green, blue, and white test blocks with a black border. The pattern appears at startup in bench mode and when you select **Send test pattern**. |
| [test_camera.c](main/test_camera.c) | USB-OTG GPIO 19/20 | Connect camera `349c:3307` to USB-OTG with 5 V VBUS. Check that the MJPEG frame count keeps increasing. |

GPIO14 is reserved. On the ECHO line, use 1 kΩ between the HC-SR04 and GPIO5 and 2 kΩ between GPIO5 and GND. The tests assume active-low buttons, active-high LEDs, and a 128 × 128 ST7735S TFT profile. Verify the display and other physical outputs by observation.

If the TFT has a **BLK** pin, check its backlight connection. On the Elecrow DSI14437O, BLK is an active-high control input that can be held at 3.3 V to keep the backlight on. Check that VCC is 3.3 V and GND is shared. [DSI14437O schematic](https://www.elecrow.com/download/product/DSI14437O/Schematic_Diagram.pdf)
