"""Convert a UART benchmark capture into timing, memory and image-quality results."""

import argparse
import hashlib
import json
import math
from collections import defaultdict
from pathlib import Path
from PIL import Image, ImageChops


def summarize(log_path, fixture):
    cases = []
    pixels = defaultdict(bytearray)
    finished = False
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("RESULT "):
            cases.append(json.loads(line[7:]))
        elif line.startswith("RGB "):
            _, name, hex_data = line.split()
            pixels[name].extend(bytes.fromhex(hex_data))
        elif line == "BENCHMARK_END":
            finished = True
            break
    expected = ["esp_jpeg_1_4", "esp_new_jpeg_1_4", "esp_jpeg_1_8"]
    if not finished or [case["case"] for case in cases] != expected:
        raise ValueError("Expected a complete, single benchmark run")

    with Image.open(fixture) as image:
        reference = image.convert("RGB").resize((120, 80), Image.Resampling.BOX)
    for case in cases:
        count = case["successes"]
        case["errors"] = case["attempts"] - count
        case["mean_decode_ms"] = round(case["successful_us"] / (1000 * count), 3) if count else None
        case["decode_fps"] = round(1_000_000 * count / case["total_us"], 3) if count else None
        size = case["width"], case["height"]
        rgb = pixels[case["case"]]
        case["luma_mae"] = None
        case["luma_psnr_db"] = None
        if rgb:
            if len(rgb) != size[0] * size[1] * 3:
                raise ValueError(f"Incomplete UART pixels for {case['case']}")
            reconstructed = Image.frombytes("RGB", size, bytes(rgb)).resize(reference.size, Image.Resampling.BILINEAR)
            histogram = ImageChops.difference(reconstructed.convert("L"), reference.convert("L")).histogram()
            count = sum(histogram)
            mse = sum(i * i * n for i, n in enumerate(histogram)) / count
            case["luma_mae"] = round(sum(i * n for i, n in enumerate(histogram)) / count, 3)
            if mse:
                case["luma_psnr_db"] = round(10 * math.log10(255**2 / mse), 2)
            case["rgb_sha256"] = hashlib.sha256(rgb).hexdigest()
    return {"fixture_sha256": hashlib.sha256(fixture.read_bytes()).hexdigest(), "cases": cases}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uart_capture", type=Path)
    args = parser.parse_args()
    fixture = Path(__file__).with_name("main") / "fixture.jpg"
    print(json.dumps(summarize(args.uart_capture, fixture), indent=2))
