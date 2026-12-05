#!/usr/bin/env python3
"""
Python Monitoring Dashboard for Multi-ECU Automotive Network Simulator.
Connects to the Virtual CAN Broker as a passive listener and prints live vehicle telemetry.
"""

import argparse
import os
import socket
import struct
import time

FRAME_STRUCT = struct.Struct(">IBB2s8s")
CAN_FRAME_WIRE_SIZE = 16


def run_monitor(host="127.0.0.1", port=5000, duration_s=0):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((host, port))
    sock.settimeout(0.5)

    state = {
        "rpm": 0, "temp": 0, "load": 0, "eng_state": 0,
        "speed": 0, "slip": 0, "abs": 0, "abs_fault": 0,
        "gear": 0, "comm_to": 0, "sys_ok": 1,
    }
    start = time.time()
    buf = bytearray()

    try:
        while duration_s == 0 or (time.time() - start) < duration_s:
            try:
                chunk = sock.recv(CAN_FRAME_WIRE_SIZE - len(buf))
                if not chunk:
                    break
                buf.extend(chunk)
                if len(buf) == CAN_FRAME_WIRE_SIZE:
                    can_id, dlc, flags, _, data = FRAME_STRUCT.unpack(bytes(buf))
                    buf.clear()
                    if can_id == 0x100 and dlc >= 6:
                        state["rpm"] = (data[0] << 8) | data[1]
                        state["temp"] = data[2]
                        state["load"] = data[3]
                        state["eng_state"] = data[5]
                    elif can_id == 0x200 and dlc >= 8:
                        state["speed"] = data[4]
                        state["slip"] = data[5]
                        state["abs"] = data[6]
                        state["abs_fault"] = data[7]
                    elif can_id == 0x300 and dlc >= 1:
                        state["gear"] = data[0]
                    elif can_id == 0x400 and dlc >= 2:
                        state["sys_ok"] = data[0]
                        state["comm_to"] = data[1]

                    gear_str = "N" if state["gear"] == 0 else str(state["gear"])
                    print(
                        f"\r[MONITOR] RPM:{state['rpm']:4d} | SPD:{state['speed']:3d} km/h | "
                        f"GEAR:{gear_str} | TEMP:{state['temp']:3d}C | ABS:{state['abs']} | "
                        f"COMM_TO:0x{state['comm_to']:02X}",
                        end="", flush=True
                    )
            except socket.timeout:
                continue
    except KeyboardInterrupt:
        pass
    finally:
        print()
        sock.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5000)
    parser.add_argument("--duration", type=float, default=0)
    args = parser.parse_args()
    run_monitor(args.host, args.port, args.duration)
