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
| Tool bootstrap | The existing user-local Python environment was incomplete. The IDF installer selected Python 3.15 by default; the ESP-IDF v6.1.1 environment was completed with Python 3.12.16. Exporting `IDF_PYTHON_ENV_PATH=$HOME/.espressif/python_env/idf6.1_py3.12_env` before sourcing `export.sh` successfully activates IDF. No system packages were installed. |
| Toolchain | Xtensa ESP32-S3 compiler is available after sourcing the IDF environment; `idf.py --version` reports v6.1.1. |
| Serial | No `/dev/ttyUSB*` or `/dev/ttyACM*` device was present during inspection |
| USB | The host listed an HP 5MP camera (`30c9:00c0`), not the reported `349c:3307` camera. No ESP32-S3 board was enumerated. The host-side list cannot establish what is connected to the ESP32's USB-OTG port. |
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
| UVC 1.0 | **Unverified.** The inspected release documentation says UVC-compliant but does not state that this camera's UVC 1.0 descriptors/controls are supported. Parse its descriptors and start a real stream before claiming compatibility. |
| PSRAM | The component supports frame buffers allocated through the heap-capability allocator and advertises PSRAM frame buffers. Keep transfer buffers and frame buffers distinct; verify their required heap capabilities and DMA placement against the chosen component configuration. |
| Disconnect/reconnect | The component exposes a device-disconnected event. Its example keeps USB event handling active and retries opening a stream. The integrated camera service must own recovery and be tested with physical disconnect/reconnect. |
| Requested 640×480@15 | This is the initial request from the supplied camera-mode evidence, not a result on this ESP32-S3. Verify that the exact mode appears in descriptors and maintain 480×320 only as a fallback if the camera advertises it. Measure, do not claim, actual FPS. |

Espressif references:

- [USB Host UVC v2.6.0 registry README](https://components.espressif.com/components/espressif/usb_host_uvc/versions/2.6.0/readme?language=en)
- [v2.6.0 component manifest](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/idf_component.yml)
- [v2.6.0 public UVC header](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/include/usb/uvc_host.h)
- [v2.6.0 basic UVC streaming example](https://github.com/espressif/esp-usb/blob/516d55da0b051843f50eb36cbc7b9c9dda453a53/host/class/uvc/usb_host_uvc/examples/basic_uvc_stream/main/basic_uvc_stream.c)
- [Current ESP USB Host documentation](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html)
- [ESP-IDF USB Host documentation](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32s3/api-reference/peripherals/usb_host.html)

### USB and physical validation boundary

The ESP32-S3 USB-OTG connection is on GPIO19/20 and remains reserved. The ESP32-S3's internal USB-OTG and USB-Serial/JTAG controllers share a PHY; keep programming/debugging on the board's separate USB-UART bridge while testing host mode, and do not assume built-in USB-Serial/JTAG can operate simultaneously. The board and attached camera were not available for inspection, so the exact connector, external power arrangement, and target-side enumeration still need to be recorded at the bench.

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
- The target board and reported camera were not available on the inspected host; physical connection and camera interoperability remain unverified.
- No empirical traffic-performance or camera-FPS results exist yet.
