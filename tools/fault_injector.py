#!/usr/bin/env python3
"""
Phase 7: Fault Injection Controller
Supports:
- Communication faults (delay_ms, corrupt_rate, drop_ids) via Broker UDP control port 5001
- Sensor faults (Engine RPM/Temp, ABS wheel sensor mask) via CAN ID 0x700
- Broker metrics query (bus utilization, latency, contentions)
"""

import argparse
import json
import socket
import struct

FRAME_STRUCT = struct.Struct(">IBB2s8s")


def send_broker_ctrl(host: str, ctrl_port: int, payload: dict) -> dict:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(2.0)
    sock.sendto(json.dumps(payload).encode("utf-8"), (host, ctrl_port))
    data, _ = sock.recvfrom(2048)
    sock.close()
    return json.loads(data.decode("utf-8"))


def send_can_fault(host: str, port: int, ecu_target: int, fault_code: int):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((host, port))
    data = bytes([ecu_target & 0xFF, fault_code & 0xFF, 0, 0, 0, 0, 0, 0])
    sock.sendall(FRAME_STRUCT.pack(0x700, 8, 0, b"\x00\x00", data))
    sock.close()


def main():
    parser = argparse.ArgumentParser(description="Multi-ECU Fault Injection Controller")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5000)
    parser.add_argument("--ctrl-port", type=int, default=5001)
    parser.add_argument("--delay-ms", type=int, default=None)
    parser.add_argument("--corrupt-rate", type=float, default=None)
    parser.add_argument("--drop-ids", default=None, help="Comma-separated CAN IDs (e.g. 0x200)")
    parser.add_argument("--engine-fault", type=int, choices=[0, 1, 2], default=None,
                        help="0=clear, 1=RPM sensor, 2=Temp/Overheat")
    parser.add_argument("--abs-fault-mask", type=lambda x: int(x, 0), default=None,
                        help="Bitmask 0x00..0x0F for FL,FR,RL,RR wheel sensors")
    args = parser.parse_args()

    ctrl_cmd = {}
    if args.delay_ms is not None:
        ctrl_cmd["delay_ms"] = args.delay_ms
    if args.corrupt_rate is not None:
        ctrl_cmd["corrupt_rate"] = args.corrupt_rate
    if args.drop_ids is not None:
        ctrl_cmd["drop_ids"] = [int(x, 0) for x in args.drop_ids.split(",") if x.strip()]

    stats = send_broker_ctrl(args.host, args.ctrl_port, ctrl_cmd)
    print(f"[FAULT_CTRL] Broker stats: {stats}")

    if args.engine_fault is not None:
        send_can_fault(args.host, args.port, 1, args.engine_fault)
        print(f"[FAULT_CTRL] Injected Engine fault={args.engine_fault}")

    if args.abs_fault_mask is not None:
        send_can_fault(args.host, args.port, 2, args.abs_fault_mask)
        print(f"[FAULT_CTRL] Injected ABS sensor mask=0x{args.abs_fault_mask:02X}")


if __name__ == "__main__":
    main()
