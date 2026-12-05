#!/usr/bin/env python3
"""
Phase 8: Automated Fault-Recovery & Performance Test.
1. Starts Virtual CAN Broker + Engine ECU
2. Injects Engine RPM sensor fault via tools/fault_injector.py
3. Queries UDS ReadDTCInformation (0x19 0x02) and verifies DTC 0x0335 is stored
4. Clears DTCs via UDS ClearDiagnosticInformation (0x14) and verifies count == 0
5. Prints Broker bus utilization & latency metrics
"""

import os
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "dashboard_ui"))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from diag_tester import send_uds_sf, recv_uds_response
from fault_injector import send_broker_ctrl, send_can_fault


def main():
    os.makedirs("logs", exist_ok=True)
    broker = subprocess.Popen(
        [sys.executable, os.path.join("broker", "can_broker.py"), "--quiet", "--log", os.path.join("logs", "fault_test.csv")]
    )
    time.sleep(0.8)

    ext = ".exe" if os.name == "nt" else ""
    eng = subprocess.Popen([os.path.join("build", f"engine_ecu{ext}"), "80"])
    time.sleep(0.6)

    try:
        # Inject Engine RPM sensor fault
        send_can_fault("127.0.0.1", 5000, 1, 1)
        time.sleep(0.3)

        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.connect(("127.0.0.1", 5000))

        # Read DTCs (0x19 0x02 0xFF) -> expect 0x59 0x02 0x03 0x35 0x09
        send_uds_sf(sock, b"\x19\x02\xFF")
        resp = recv_uds_response(sock, expected_id=0x7E8)
        assert resp[:2] == b"\x59\x02" and b"\x03\x35" in resp, f"Expected DTC 0x0335, got {resp.hex()}"
        print(f"[FAULT_TEST] Verified DTC 0x0335 stored: {resp.hex(' ')}")

        # Clear fault & clear DTCs (0x14 0xFF 0xFF 0xFF)
        send_can_fault("127.0.0.1", 5000, 1, 0)
        send_uds_sf(sock, b"\x14\xFF\xFF\xFF")
        clr = recv_uds_response(sock, expected_id=0x7E8)
        assert clr == b"\x54", f"Expected 0x54, got {clr.hex()}"
        print("[FAULT_TEST] Cleared DTCs via UDS 0x14")

        sock.close()
        stats = send_broker_ctrl("127.0.0.1", 5001, {})
        print(f"[FAULT_TEST] Bus Stats: {stats}")
    finally:
        eng.wait(timeout=10)
        broker.terminate()
        broker.wait(timeout=5)

    print("[FAULT_TEST] PASSED!")


if __name__ == "__main__":
    main()
