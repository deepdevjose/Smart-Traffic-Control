# UVC recovery test record

The tests ran on 13 December 2026 on the Smart Traffic ESP32-S3 prototype with USB camera `349c:3307` and 480 × 320 MJPEG. The controller ran in adaptive mode. These are single bench observations from the recovery implementation recorded in commit `ae2d070`.

| Test | Method | Observation | Result |
| --- | --- | --- | --- |
| Loss of incoming frames with the camera still connected | Built with `SMART_TRAFFIC_TEST_UVC_STALL=ON`. The test callback suppressed publication of frames for 4.5 s once after startup. | The UART logged the injected loss at 3.627 s and reported `ESP_ERR_TIMEOUT` at 6.747 s, 3.120 s later on the same log clock. A subsequent UART status sample showed camera phase 3, 480 × 320, and four frames in the new session. It also showed the traffic controller in its normal phase sequence with two transitions recorded. | The watchdog reopened the stream with the camera still plugged in. The exact time of the first recovered frame was outside the recorded status samples. |
| Physical USB-OTG disconnect and reconnect | Restored the normal build with `SMART_TRAFFIC_TEST_UVC_STALL=OFF`. Unplugged only the camera, then plugged it back in while the ESP32 remained powered. | HTTP polling observed the disconnected state. A later status response showed 41 frames at 480 × 320 and 59 s of controller uptime. The same response showed 19 traffic phase transitions. | The camera resumed delivering frames without a board reboot. The polling run did not capture the exact instant of reconnection. |

## Evidence excerpts

The firmware serial log captured the two timestamps below. These establish the time from the first deliberately discarded frame to the logged timeout.

```text
I (3627) camera: Injecting a 4.5 s loss of frames
W (6747) camera: UVC session ended: ESP_ERR_TIMEOUT
```

The sampled traffic states and counters show that the controller continued its phase sequence while recovery was exercised. The check used firmware telemetry and did not measure the physical GPIO waveforms. The tests covered frame starvation and physical hot-plug. Direct injection of a USB transfer error and repeated-cycle reliability remain unmeasured.

See the [six streaming and preprocessing runs](vision_benchmark_60s.json) for the separate performance test conducted after physical reconnection.
