# ESP32-S3 JPEG decoder microbenchmark

This ESP-IDF project runs independently of the Smart Traffic firmware. It decodes the same synthetic 480 × 320 baseline 4:2:0 JPEG in all cases. The input bytes and RGB888 outputs reside in PSRAM. The output is 16-byte aligned. Input copy, decoder setup and UART output are outside the timing interval. Each case warms up once then attempts 24 decodes. FPS is successful frames divided by summed decode-call time.

1. Compare `esp_jpeg` 1.3.2 and `esp_new_jpeg` 1.0.2 at 120 × 80.
2. Compare 120 × 80 and 60 × 40 using `esp_jpeg` 1.3.2.

The UART record includes minimum free internal RAM and PSRAM during each case, plus the largest free blocks sampled with the case buffers still allocated. The analyzer checks the complete RGB capture and compares grayscale against a full Pillow decode reduced to 120 × 80 using BOX. It bilinearly expands the 60 × 40 result to the same grid before calculating MAE and PSNR. These are image-fidelity metrics on one synthetic frame. The benchmark measures decoder throughput without a concurrent live stream.

Activate ESP-IDF in the repository root and run the bench image temporarily:

```sh
idf.py -C tests/jpeg_decoder -p /dev/ttyUSB0 app-flash monitor | tee /tmp/jpeg-decoder-uart.log
```

Exit the monitor after `BENCHMARK_END`. With Pillow installed in the Python environment used for analysis:

```sh
python tests/jpeg_decoder/analyze.py /tmp/jpeg-decoder-uart.log
idf.py -D SMART_TRAFFIC_TEST_UVC_STALL=OFF -p /dev/ttyUSB0 flash
```

The last command restores the normal Smart Traffic firmware. Do not erase flash when switching between these builds.
