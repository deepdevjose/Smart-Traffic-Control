# Smart Traffic Control System

ESP-IDF firmware for the IOT214TC Coursework 2 traffic-control project. The project targets the ESP32-S3-WROOM-1-N16R8 on an ESP32-S3-DevKitC-1 N038 v1.1.

## Project status

- Phase 0: host environment inventory and official UVC-driver review completed. A CH340 serial bridge is present; target identity, board-side USB power, and physical camera compatibility remain unverified.
- Phase 1: minimal ESP-IDF foundation builds successfully. No flash or hardware test has been performed.
- Phase 2: the separate diagnostic project provides gated LED, button, ultrasonic acquisition and buzzer tests. These are not integrated into the main firmware and have not been tested on hardware. The TFT controller remains unidentified.
- Later phases: controller, camera, networking, integration, and experimental validation are not implemented yet.

The pinned GitHub Actions workflow builds the ESP32-S3 target with the same ESP-IDF release.

See [docs/engineering-plan.md](docs/engineering-plan.md) for phase gates, findings, and unresolved compatibility checks.
The separate [hardware diagnostic project](diagnostics/README.md) provides gated
bench tests; its build does not establish physical functionality.

## Firmware baseline

- ESP-IDF: **v6.1.1** (the installed checkout used for this project; `esp-idf` v6.1.1 is within the UVC component's declared `>=5.0` range).
- Target: `esp32s3`.
- Flash: 16 MB.
- PSRAM: OPI, configured at 80 MHz and available through the capability allocator. Large camera frame buffers must request PSRAM explicitly; USB DMA buffers must satisfy the USB driver's memory requirements.
- Partition table: NVS, PHY initialization data, and one 4 MiB factory application. OTA and a separate filesystem partition are not enabled in this foundation.

## Build

The project requires the ESP-IDF v6.1.1 toolchain. Activate the existing local installation (or the matching installation on another development host), then build:

```sh
export IDF_PYTHON_ENV_PATH="$HOME/.espressif/python_env/idf6.1_py3.12_env"
source "$HOME/.espressif/v6.1.1/esp-idf/export.sh"
idf.py set-target esp32s3
idf.py build
```

The explicit Python environment path is needed on the inspected Fedora host because its default `python3` is 3.15 while the installed ESP-IDF environment was provisioned with Python 3.12. Its interpreter link currently points to a session-local shim, which may disappear when the session is cleaned up; if that happens, repair or recreate the user-local ESP-IDF Python environment before building. On another host, set the path to that host's matching ESP-IDF Python environment.

`set-target` configures the local ignored `sdkconfig`; `sdkconfig.defaults` and `partitions.csv` provide the tracked project defaults. Do not flash a board until its USB/UART port, target identity, and recovery path are confirmed.

## Hardware constraints

GPIO assignments are centralized in [hardware_config.hpp](components/hardware_config/include/hardware_config.hpp). They follow the supplied left-header wiring and must not be changed without approval and a corresponding wiring change. GPIO14, GPIO19/20, GPIO33–37, and GPIO43/44 are reserved as documented in that header.

The traffic-light module provides only one physical three-LED signal; the second approach is logical until additional hardware is authorized. The single HC-SR04 measures one physical location and cannot verify separate lane counts. Buttons 2 and 3 provide simulated approach demand. TFT controller identity, button polarity, and buzzer electrical limits must be confirmed before their drivers are finalized.

The button component requires the caller to select the confirmed active level, pull configuration, and nonzero debounce interval for each fixed input. It emits debounced press and release events, including a press held at startup, and uses no delays. A future acquisition task must sample regularly and consume every event; detection latency depends on its sampling interval. The foundation application does not configure or sample the pins.

The host-only debounce tests can be run without a board:

```sh
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Icomponents/buttons/include components/buttons/button_debouncer.cpp \
  test/button_debouncer_test.cpp -o /tmp/button_debouncer_test
/tmp/button_debouncer_test
```

Ultrasonic filtering is independent of GPIO acquisition. It converts echo pulse width using a configured sound speed, rejects out-of-range readings, and applies a three-sample median, presence hysteresis, and event cooldown. Timeouts and invalid readings reset the filter and report presence as unknown; a reading inside the hysteresis band also remains unknown until presence is established. This estimates presence at one sensor location, not verified vehicle counts. Thresholds, sound speed, and cooldown require calibration and are not configured in the foundation application.

```sh
c++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  -Icomponents/ultrasonic/include components/ultrasonic/ultrasonic_filter.cpp \
  test/ultrasonic_filter_test.cpp -o /tmp/ultrasonic_filter_test
/tmp/ultrasonic_filter_test
```

## Camera

The camera is USB UVC, not an `esp_camera` device. The reviewed Espressif `usb_host_uvc` v2.6.0 component supports MJPEG, bulk transfers, format negotiation, frame buffers in PSRAM, and exact VID/PID matching. Its source selects the 26-byte video streaming control size for UVC versions below 1.1. The planned initial mode is 640×480 MJPEG at 15 FPS, subject to camera descriptor negotiation and real-hardware testing. UVC 1.0 behavior for the reported camera has not been verified.

## Safety and evidence

The repository does not claim successful flashing, peripheral operation, camera capture, measured FPS, or traffic-performance improvement. Those require physical tests and recorded measurements. No Wi-Fi password or other secret is checked in; AP credentials must be provided through a local configuration mechanism when networking is implemented.
