"""Compare concurrent video and vision with and without synthetic snapshot requests."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import threading
import time
import urllib.request
from urllib.parse import urlsplit, urlunsplit

import serial


def run(base_url, port, seconds, repeats):
    address = urlsplit(base_url)
    stream_url = urlunsplit((address.scheme, f"{address.hostname}:81", "/stream", "", ""))
    stop, ready = threading.Event(), threading.Event()
    stream_errors = []
    http = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def receive_video():
        try:
            with http.open(stream_url, timeout=5) as response:
                if not response.headers.get("Content-Type", "").startswith("multipart/x-mixed-replace"):
                    raise ValueError("Expected the live MJPEG stream")
                ready.set()
                while not stop.is_set():
                    if not response.read1(65536):
                        raise EOFError("MJPEG stream ended during the benchmark")
        except Exception as error:
            stream_errors.append(str(error))
            ready.set()

    def get(path):
        with http.open(base_url + "/api/" + path, timeout=4) as response:
            return json.load(response)

    def check_video():
        if stream_errors:
            raise RuntimeError(stream_errors[0])

    uart = serial.Serial(baudrate=115200, timeout=0.2)
    uart.port = port
    uart.dtr = uart.rts = False

    def command(data, prefix):
        uart.write(data)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            message = uart.readline().strip()
            if message.startswith(prefix):
                return message.split()
        raise RuntimeError(f"No reply to {data!r}. Check the benchmark build and serial port.")

    memory_keys = ("internal_free", "internal_largest", "psram_free", "psram_largest")

    def measure(load):
        command(b"r", b"EVIDENCE_BENCH_RESET")
        _, saved_start, _ = command(b"v", b"EVIDENCE_BENCH ")
        start_status = get("status")
        start = get("vision")
        if not start["enabled"] or start_status["traffic"]["mode"] != "smart":
            raise RuntimeError("Enable live vision and start the controller in adaptive mode.")
        minimum = {key: start[key] for key in memory_keys}
        requests = 0
        started = time.monotonic()
        next_capture = started
        deadline = started + seconds
        while time.monotonic() < deadline:
            check_video()
            status = get("status")
            vision = get("vision")
            for key in minimum:
                minimum[key] = min(minimum[key], vision[key])
            now = time.monotonic()
            traffic = status["traffic"]
            # Leave time for a frame in this red period and for the final queued write.
            if (load and next_capture <= now < deadline - 1.5
                    and traffic["ns"] == 1 and traffic["remaining_ms"] >= 650):
                uart.write(b"e")
                requests += 1
                next_capture = now + 1.25
            time.sleep(max(0, min(0.25, deadline - time.monotonic())))
        end = get("vision")
        elapsed = time.monotonic() - started
        _, saved_end, max_delay = command(b"v", b"EVIDENCE_BENCH ")
        end_status = get("status")
        check_video()
        processed = end["processed"] - start["processed"]
        sent = end["stream_frames_sent"] - start["stream_frames_sent"]
        received = end_status["camera"]["frames"] - start_status["camera"]["frames"]
        switches = end_status["traffic"]["switches"] - start_status["traffic"]["switches"]
        saved = int(saved_end) - int(saved_start)
        if min(processed, sent, received, switches) <= 0 or not end["enabled"]:
            raise RuntimeError("The controller, UVC camera, stream or recognition stopped during the interval.")
        if (load and not 0 < saved <= requests) or (not load and saved):
            raise RuntimeError(f"Unexpected snapshot count: {saved} writes for {requests} requests.")
        return {
            "elapsed_s": round(elapsed, 3),
            "uvc_frames": received,
            "uvc_fps": round(received / elapsed, 3),
            "stream_frames": sent,
            "stream_fps": round(sent / elapsed, 3),
            "vision_frames": processed,
            "vision_fps": round(processed / elapsed, 3),
            "vision_decode_errors": end["decode_errors"] - start["decode_errors"],
            "phase_transitions": switches,
            "max_scheduled_transition_delay_ms": int(max_delay),
            "snapshot_requests": requests,
            "snapshots_saved": saved,
            "sampled_min_bytes": {key: min(value, end[key]) for key, value in minimum.items()},
        }

    clock = urllib.request.Request(base_url + "/api/analytics/time", data=b"",
                                   headers={"X-Traffic-UTC": str(time.time_ns() // 1_000_000)})
    with http.open(clock, timeout=5):
        pass
    uart.open()
    viewer = threading.Thread(target=receive_video, daemon=True)
    viewer.start()
    result = {"started_utc": datetime.now(timezone.utc).isoformat(), "pairs": []}
    try:
        if not ready.wait(6):
            raise RuntimeError("Timed out waiting for MJPEG")
        check_video()
        if command(b"c", b"EVIDENCE_BENCH_CLEAN") != [b"EVIDENCE_BENCH_CLEAN"]:
            raise RuntimeError("Could not clear the benchmark snapshot directory")
        for index in range(repeats):
            pair = {}
            for load in ((False, True) if index % 2 == 0 else (True, False)):
                condition = "snapshots" if load else "idle"
                pair[condition] = measure(load)
                print(f"Pair {index + 1} {condition}: {pair[condition]}", flush=True)
            result["pairs"].append(pair)
        return result
    finally:
        stop.set()
        try:
            if command(b"c", b"EVIDENCE_BENCH_CLEAN") != [b"EVIDENCE_BENCH_CLEAN"]:
                raise RuntimeError("Could not clear the benchmark snapshot directory")
        finally:
            uart.close()
            viewer.join(timeout=6)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default="http://192.168.4.1")
    parser.add_argument("--port", default="/dev/ttyUSB0")
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.seconds < 15 or args.repeats < 1:
        parser.error("Use at least 15 seconds per interval and at least one pair.")
    result = run(args.url.rstrip("/"), args.port, args.seconds, args.repeats)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
