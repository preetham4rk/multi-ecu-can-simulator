#!/usr/bin/env python3
"""
Automated test for IDS ECU (ecus/ids_ecu.c):
Launches ids_ecu, injects an unauthorized 0x700 frame, and asserts an ALERT is logged.
"""

import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from fault_injector import send_can_fault


def main():
    os.makedirs("logs", exist_ok=True)
    broker = subprocess.Popen(
        [sys.executable, os.path.join("broker", "can_broker.py"), "--quiet", "--log", os.path.join("logs", "ids_test.csv")]
    )
    time.sleep(0.8)

    ext = ".exe" if os.name == "nt" else ""
    ids = subprocess.Popen(
        [os.path.join("build", f"ids_ecu{ext}"), "30"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    time.sleep(0.4)

    try:
        send_can_fault("127.0.0.1", 5000, 1, 1)
        out, _ = ids.communicate(timeout=10)
    finally:
        broker.terminate()
        broker.wait(timeout=5)

    assert "[IDS_ECU] ALERT #1" in out, f"Expected IDS alert, got:\n{out}"
    print("[IDS_TEST] PASSED! IDS ECU detected unauthorized 0x700 frame.")


if __name__ == "__main__":
    main()
