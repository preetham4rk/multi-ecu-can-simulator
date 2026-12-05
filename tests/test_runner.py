#!/usr/bin/env python3
"""
Phase 8: Automated CAN Integration & Performance Test Runner.
"""

import csv
import os
import subprocess
import sys
import time


def main():
    os.makedirs("logs", exist_ok=True)
    log_path = os.path.join("logs", "ci_bus.csv")
    broker = subprocess.Popen(
        [sys.executable, os.path.join("broker", "can_broker.py"), "--quiet", "--log", log_path]
    )
    time.sleep(0.8)

    try:
        ext = ".exe" if os.name == "nt" else ""
        ecus = [
            subprocess.Popen([os.path.join("build", f"engine_ecu{ext}"), "80"]),
            subprocess.Popen([os.path.join("build", f"abs_ecu{ext}"), "80"]),
            subprocess.Popen([os.path.join("build", f"transmission_ecu{ext}"), "80"]),
            subprocess.Popen([os.path.join("build", f"dashboard_ecu{ext}"), "80"]),
        ]
        time.sleep(1.0)
        diag = subprocess.run([sys.executable, os.path.join("dashboard_ui", "diag_tester.py")], check=True)
        assert diag.returncode == 0
        for p in ecus:
            assert p.wait(timeout=15) == 0, "ECU exited with non-zero code"
    finally:
        broker.terminate()
        broker.wait(timeout=5)

    seen_ids = set()
    timestamps = []
    with open(log_path, "r", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            seen_ids.add(row["can_id"])
            timestamps.append(float(row["timestamp_s"]))

    required = {"0x100", "0x200", "0x300", "0x400", "0x7DF"}
    missing = required - seen_ids
    assert not missing, f"Missing expected CAN IDs: {missing}"

    total_frames = len(timestamps)
    duration = (timestamps[-1] - timestamps[0]) if total_frames > 1 else 0.0
    rate = (total_frames / duration) if duration > 0 else 0.0
    print(f"[INTEGRATION] PASSED! Frames={total_frames}, Duration={duration:.2f}s, Rate={rate:.1f} msg/s")
    print(f"[INTEGRATION] Verified CAN IDs: {sorted(seen_ids)}")


if __name__ == "__main__":
    main()
