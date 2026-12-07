# Engineering Implementation Plan

## Scope and evidence status

The project is being implemented in the user's requested phases. The repository originally contained only empty scaffolding files. This change starts Phase 1 with a minimal ESP-IDF project and records the evidence and unknowns that gate later work.

### Host and toolchain inspection

| Item | Observed |
|---|---|
| Host OS | Fedora 45 |
| Python | Python 3.15.2 is the default; Python 3.12.16 is also installed |
| ESP-IDF source | `~/.espressif/v6.1.1/esp-idf`, exact tag `v6.1.1` |
| ESP-IDF shell | Initially not exported (`IDF_PATH` unset and `idf.py` absent from `PATH`) |
| Tool bootstrap | The existing user-local Python environment was incomplete. The IDF installer selected Python 3.15 by default; the ESP-IDF v6.1.1 environment was completed with Python 3.12.16. Exporting `IDF_PYTHON_ENV_PATH=$HOME/.espressif/python_env/idf6.1_py3.12_env` before sourcing `export.sh` activates IDF while its session-local Python shim exists. The missing shim was restored for the Phase 2 build; the environment will need repair or recreation if session cleanup removes it again. No system packages were installed. |
| Toolchain | Xtensa ESP32-S3 compiler is available after sourcing the IDF environment; `idf.py --version` reports v6.1.1. |
| Serial | On 2026-12-07 at the first inspection no serial device was present. At the later inspection a CH340 (`1a86:7523`, bus 003 device 006) was mapped to `/dev/ttyUSB0` and `/dev/serial/by-id/usb-1a86_USB_Serial-if00-port0`; no process was reported using the port. The bridge has no USB serial number and does not establish chip identity. |
| USB | At the later inspection the host listed the CH340 and an HP 5MP camera (`30c9:00c0`), but not the reported UVC camera (`349c:3307`). The user reports that the camera is connected to the ESP32-S3's OTG port. The host-side USB tree cannot establish camera enumeration on the ESP32. |
| Installed skills | `esp32-development` and `embedded-rtos-design` were loaded and applied. The requested `idf-ci` skill is unavailable in the installed skill catalog. |

### ESP-IDF version selection

ESP-IDF **v6.1.1** is pinned as the project baseline because that exact release is already checked out in the development environment. The official `usb_host_uvc` v2.6.0 manifest declares `idf: ">=5.0"`, targets `esp32s3`, and conditionally depends on `espressif/usb` v1.x on IDF 6.0 and newer. This makes v6.1.1 satisfy the declared version constraint; a firmware build with the managed component is still required during Phase 4.

## UVC compatibility review

The driver is Espressif's `espressif/usb_host_uvc` **v2.6.0**, not `esp_camera`. The exact registry release README, manifest, public header, example, and architecture notes were inspected.

| Requirement | Evidence-based status |
|---|---|
| ESP32-S3 | Supported target in the v2.6.0 component manifest. |
| USB Full Speed | The ESP32-S3 USB Host stack supports Full Speed. A working connection to this particular camera has not been observed. |
| Bulk transfer | The UVC component advertises bulk and isochronous transfer streaming. Camera-specific bulk operation remains a hardware test. |
| VID/PID | `uvc_host_stream_config_t.usb` accepts explicit VID/PID values (or wildcard zero values). The integration will use the reported `0x349c:0x3307`; the device has not been observed on the target. |
| MJPEG | Public stream formats include MJPEG; the component supports format negotiation. |
| UVC 1.0 | **Source-level support, camera unverified.** The v2.6.0 descriptor parser reads `bcdUVC` from the VideoControl header, and the control implementation uses a 26-byte probe/commit request for versions below 1.1. This is not proof that this camera's descriptors, controls, or stream work. Capture its target-side descriptors and real frames before claiming compatibility. |
| PSRAM | The component supports frame buffers allocated through the heap-capability allocator and advertises PSRAM frame buffers. Keep transfer buffers and frame buffers distinct; verify their required heap capabilities and DMA placement against the chosen component configuration. |
| Disconnect/reconnect | The component exposes a device-disconnected event. Its example keeps USB event handling active and retries opening a stream. The integrated camera service must own recovery and be tested with physical disconnect/reconnect. |
| Requested 640×480@15 | This is the initial request from the supplied camera-mode evidence, not a result on this ESP32-S3. Verify that the exact mode appears in descriptors and maintain 480×320 only as a fallback if the camera advertises it. Measure, do not claim, actual FPS. |

Espressif references:

- [USB Host UVC v2.6.0 registry README](https://components.espressif.com/components/espressif/usb_host_uvc/versions/2.6.0/readme?language=en)
- [v2.6.0 component manifest](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/idf_component.yml)
- [v2.6.0 public UVC header](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/include/usb/uvc_host.h)
- [v2.6.0 basic UVC streaming example](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/examples/basic_uvc_stream/main/basic_uvc_stream.c)
- [v2.6.0 UVC control implementation](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/uvc_control.c)
- [v2.6.0 UVC descriptor parsing](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/uvc_descriptor_parsing.c)
- [Espressif USB hub dual-camera example](https://github.com/espressif/esp-iot-solution/tree/master/examples/usb/host/usb_hub_dual_camera)
- [Current ESP USB Host documentation](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html)
- [ESP-IDF USB Host documentation](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32s3/api-reference/peripherals/usb_host.html)

### USB and physical validation boundary

The ESP32-S3 USB-OTG connection is on GPIO19/20 and remains reserved. The ESP32-S3's internal USB-OTG and USB-Serial/JTAG controllers share a PHY; keep programming/debugging on the board's separate USB-UART bridge while testing host mode, and do not assume built-in USB-Serial/JTAG can operate simultaneously. The user reports a camera connected through ESP32-S3 OTG; the host sees a CH340 serial bridge, but neither proves the exact board, camera power path, or target-side enumeration. The adapter, supply arrangement, common ground, VBUS voltage and current capability, and backfeed protection must be checked at the bench. Do not change the wiring or USB power arrangement without approval.

### Camera bench acceptance and safe recovery

The following checks remain **not run**. USB discovery on the computer sees the serial bridge, not devices downstream of the ESP32's USB host. The bridge's USB bulk endpoints are serial-converter endpoints, not evidence of camera bulk streaming.

1. Confirm that the mapped serial port belongs to the intended ESP32-S3, establish exclusive bench ownership, and record the module marking, current running image, BOOT/RESET access, flash layout, and a known-good restoration path. Serial open, bootloader probing, and monitoring can reset a board; do not assume they are non-invasive. Do not erase flash or alter eFuses.
2. Record the existing OTG adapter, camera VBUS source, ESP32 supply source, common ground, VBUS at the camera, supply current capability, and backfeed/overcurrent protection. Confirm electrical safety before exercising USB host; no wiring changes are authorized by this checklist.
3. If the running firmware already exposes target-side USB descriptors, capture its logs without resetting it where possible. Otherwise, obtain authorization before replacing the running application with a diagnostic image and use only that image's generated flash arguments. Record the source revision, image identity, exact IDF/component versions and resolved configuration.
4. On the ESP32, capture the device and configuration descriptors: VID/PID, speed, VideoControl `bcdUVC`, VideoStreaming interfaces, endpoint transfer type and maximum packet size, MJPEG frame sizes, and frame intervals. Compare them to the reported `349c:3307`, UVC 1.00, Full Speed, bulk, 640×480 at 15 FPS, and fallback 480×320. A mismatch is an observed finding, not a reason to silently substitute a mode.
5. Negotiate the target MJPEG mode using the UVC host driver and capture actual complete frames. Check JPEG start/end markers and decode captured frames independently on a host; report the number of frames, measurement interval and measured FPS. A successful descriptor parse or stream-open call alone is not a frame pass. Record transfer errors, dropped frames, heap and PSRAM usage.
6. Only with safe, authorized physical handling, disconnect and reconnect the camera and verify that the host reports removal, frees or returns outstanding frame buffers, re-enumerates the same device, and obtains new decodable frames. Restore the known-good image and record the final hardware and firmware state if the diagnostic was temporary.

The [basic UVC example](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/examples/basic_uvc_stream/main/basic_uvc_stream.c) illustrates the host event task, UVC stream callbacks and explicit frame return; it does not by itself establish the above acceptance results. The hub example is useful architectural prior art, not proof of this single-camera setup or a ready-to-flash project image.

## Implementation sequence and acceptance gates

### Phase 0 — Environment and driver preflight

- [x] Inventory repository, Fedora host, installed ESP-IDF source, tools, ports, and host-visible USB devices.
- [x] Load ESP32 development and RTOS skills; report missing `idf-ci` skill.
- [x] Verify official UVC component features, IDF range, matching target, VID/PID configuration, frame allocation options, and disconnect event model.
- [x] Complete user-local ESP-IDF Python/tool bootstrap and verify `idf.py --version` and the Xtensa compiler.
- [x] Demonstrate the minimal project build.
- [ ] Inspect/record the ESP32-S3's actual USB-OTG power/wiring arrangement and target-side camera descriptors.
- [ ] Verify UVC 1.0 behavior with the reported physical camera.

Phase 0 is not fully accepted while target-side hardware checks remain unavailable.

### Phase 1 — Project foundation

- [x] Add top-level ESP-IDF CMake project, main component, and one canonical GPIO configuration component.
- [x] Configure ESP32-S3-oriented 16 MB flash, OPI PSRAM, and a 4 MiB factory app partition.
- [x] Build with the pinned ESP-IDF release and resolve all project errors.
- [x] Confirm the resolved sdkconfig and generated partition table from the build.
- [x] Add a GitHub Actions build using pinned ESP-IDF and action versions.

No flash operation is part of this phase.

### Phase 1 build result

The project built successfully with ESP-IDF v6.1.1 and the ESP32-S3 target. The generated configuration selects 16 MB flash, octal PSRAM at 80 MHz, and the capability allocator. The generated partition table contains NVS (24 KiB), PHY initialization data (4 KiB), and a 4 MiB factory application. The built application image is 0x2bdc0 bytes, leaving 96% of the application partition available. This is a compile/configuration result only; it does not demonstrate boot, PSRAM operation, GPIO behavior, or camera compatibility on hardware.

### Phase 2 — Peripheral drivers

Implement one component per device, with all pin references imported from `hardware_config`. Before activating hardware, confirm button active levels, buzzer module supply/drive limits, TFT controller identity, and display backlight wiring. Test sensor raw readings and timeout behavior, button edge/debounce behavior, and safe LED/buzzer defaults independently.

**In progress:** the buttons component provides a caller-configured GPIO input and non-blocking debounce logic, with host tests for bounce, press/release, held-at-startup, and invalid timing. The ultrasonic component implements host-tested pulse conversion, three-sample median filtering, hysteresis, cooldown, and explicit unknown state on invalid input or timeout; it has no trigger or echo acquisition yet. Both components build but are not used by the foundation application. Button polarity, pull choice, debounce interval, sampling period, and physical press/release behavior remain unverified; no button pins are initialized by the application. Ultrasonic parameters require calibration. The rest of the peripheral drivers and their hardware tests remain outstanding.

The separate [hardware diagnostic project](../diagnostics/README.md) adds an
RMT-based trigger/echo acquisition path and gated LED, button, ultrasonic and
buzzer bench tests. These are diagnostic-only, default-disabled, and not yet
verified on the board. The TFT controller is still unidentified, and USB UVC
remains separate. No Phase 2 physical acceptance criterion has been passed.

### Phase 3 — Traffic controller

Implement the traffic finite-state machine and host-testable transition logic before GPIO integration. Conflicting greens must be impossible, all conflicting transitions must include yellow and all-red clearance, emergency requests must use the same safe transition path, and sensor/camera faults must not block controller progress. Keep the one physical signal distinct from the second logical signal. Do not claim vehicle counts from the one HC-SR04.

### Phase 4 — Camera

Add the exact `espressif/usb_host_uvc` v2.6.0 dependency and pin the resolved component lockfile. Start with descriptor enumeration and the reported 640×480 MJPEG/15 FPS request; test frame ownership/return, memory placement, disconnect, and reconnect before exposing frames to other components. If descriptors or controls are incompatible, isolate the camera as unavailable without taking down traffic control.

### Phase 5 — Wi-Fi and dashboard

Add a local SoftAP and HTTP APIs without placing credentials in source control. Keep the web server and stream sender separate from acquisition and traffic control. A disconnected camera must leave `/`, `/api/status`, and `/api/metrics` available. Stream clients may consume copied/leased frames only through a bounded ownership protocol.

### Phase 6 — Integration and measurements

Use separate acquisition, control, USB/camera, networking, and health responsibilities. Pass cross-task state with queues/events and protect shared frame state with an explicit bounded ownership scheme. Set task periods, priorities, stacks, and WCET budgets from measured requirements rather than guessed values; add heartbeat and stack-high-water monitoring. Measure CPU, heap/PSRAM, actual FPS, control timing, and HTTP latency under concurrent load.

### Phase 7 — Experimental validation

Run repeatable low-demand, high-demand, and emergency scenarios with logged inputs and outputs. Compare fixed and smart modes using measured outcomes; report raw measurements and uncertainty, and do not assert improvement without evidence.

## Initial architecture

```mermaid
flowchart LR
    Buttons -->|events/queue| Controller
    Ultrasonic -->|measurements/queue| Controller
    Controller -->|phase command| SignalOutputs
    Controller -->|state snapshot| Telemetry
    UVC -->|owned frame buffers| FrameService
    FrameService -->|bounded frame lease| HTTP
    Telemetry --> HTTP
    HTTP -->|requests/events| Controller
    Controller --> Display
    Health --> Telemetry
```

The camera, HTTP transmission, display refresh, and logging must not execute in the traffic-control path. One task owns each physical peripheral. Periodic tasks will use fixed-rate scheduling; exact periods and WCET values remain unassigned until validated requirements and measurements exist.

## Known limitations and open hardware facts

- One ultrasonic sensor provides one physical presence measurement, not independent lane counts or verified vehicle counting.
- One physical three-LED module can represent only one physical signal; the other direction is logical/display-only.
- Button electrical polarity, TFT controller IC, backlight control, and buzzer electrical limits are not confirmed.
- A CH340 bridge is visible and the user reports the target-side camera connection, but board identity, USB power path, camera descriptors and interoperability remain unverified.
- No empirical traffic-performance or camera-FPS results exist yet.
