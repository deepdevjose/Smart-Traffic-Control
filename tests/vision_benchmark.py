"""Compare the live MJPEG stream with image preprocessing paused and running."""

import argparse
import json
import sys
import threading
import time
import urllib.request
from urllib.parse import urlsplit, urlunsplit


def run(base_url, seconds, repeats=1):
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    address = urlsplit(base_url)
    stream_url = urlunsplit((address.scheme, f"{address.hostname}:81", "/stream", "", ""))
    stop, ready = threading.Event(), threading.Event()
    errors = []

    def receive_video():
        try:
            with opener.open(stream_url, timeout=5) as response:
                if not response.headers["Content-Type"].startswith("multipart/x-mixed-replace"):
                    raise ValueError("Expected MJPEG stream")
                ready.set()
                while not stop.is_set():
                    if not response.read1(65536):
                        raise EOFError("MJPEG stream ended during the benchmark")
        except Exception as error:
            errors.append(error)
            ready.set()

    def request(path, headers=None):
        method = "POST" if headers is not None else "GET"
        req = urllib.request.Request(base_url.rstrip("/") + path, headers=headers or {}, method=method)
        with opener.open(req, timeout=4) as response:
            return json.load(response)

    def select(enabled):
        return request("/api/vision", {"X-Traffic-Vision": str(int(enabled))})

    def measure(enabled):
        select(enabled)
        time.sleep(.5)
        start = request("/api/vision")
        started = time.monotonic()
        time.sleep(seconds)
        end = request("/api/vision")
        elapsed = time.monotonic() - started
        processed = end["processed"] - start["processed"]
        frames = end["stream_frames_sent"] - start["stream_frames_sent"]
        if end["enabled"] != enabled or not frames or bool(processed) != enabled:
            raise RuntimeError(f"Unexpected counters during measurement: {end}")
        def mean_time(stage):
            key = f"{stage}_total_us"
            return round((end[key] - start[key]) / processed) if processed else None
        return {
            "elapsed_s": round(elapsed, 2),
            "stream_fps": round(frames / elapsed, 2),
            "processed_frames": processed,
            "vision_fps": round(processed / elapsed, 2),
            "skipped_frames": end["skipped"] - start["skipped"],
            "decode_errors": end["decode_errors"] - start["decode_errors"],
            "mean_jpeg_copy_us": mean_time("jpeg_copy"),
            "mean_decode_us": mean_time("decode"),
            "mean_roi_preprocess_us": mean_time("roi_preprocess"),
            "mean_pipeline_us": mean_time("pipeline"),
            "internal_free_bytes": end["internal_free"],
            "internal_largest_bytes": end["internal_largest"],
            "psram_free_bytes": end["psram_free"],
            "psram_largest_bytes": end["psram_largest"],
        }

    original = request("/api/vision")["enabled"]
    viewer = threading.Thread(target=receive_video, daemon=True)
    viewer.start()
    try:
        if not ready.wait(6) or errors:
            raise RuntimeError(f"Could not start video: {errors}")
        result = []
        for run_number in range(repeats):
            # Alternate the order so drift does not always favor the same condition.
            order = (False, True) if run_number % 2 == 0 else (True, False)
            pair = {}
            for enabled in order:
                condition = "running" if enabled else "paused"
                pair[condition] = measure(enabled)
                if repeats > 1:
                    print(f"Trial {run_number + 1}/{repeats}, {condition}: {pair[condition]}",
                          file=sys.stderr, flush=True)
            result.append(pair)
        if errors:
            raise RuntimeError(f"Video was interrupted: {errors}")
        return result[0] if repeats == 1 else result
    finally:
        stop.set()
        try:
            select(original)
        finally:
            viewer.join(timeout=6)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default="http://192.168.4.1")
    parser.add_argument("--seconds", type=float, default=10)
    parser.add_argument("--repeats", type=int, default=1)
    args = parser.parse_args()
    if args.seconds < 1:
        parser.error("--seconds must be at least 1")
    if args.repeats < 1:
        parser.error("--repeats must be at least 1")
    print(json.dumps(run(args.url, args.seconds, args.repeats), indent=2))
