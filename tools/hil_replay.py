#!/usr/bin/env python3
"""
HIL / Drive-Cycle Replay Tool.
Replays recorded CAN frames from a CSV log file onto the Virtual CAN Bus.
"""

import argparse
import csv
import socket
import struct
import time

FRAME_STRUCT = struct.Struct(">IBB2s8s")


def main():
    parser = argparse.ArgumentParser(description="HIL CAN Drive-Cycle Replay")
    parser.add_argument("csv_file", help="Path to recorded CAN CSV log")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5000)
    parser.add_argument("--speed", type=float, default=1.0, help="Replay speed multiplier")
    args = parser.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((args.host, args.port))

    prev_ts = None
    count = 0
    with open(args.csv_file, "r", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            ts = float(row["timestamp_s"])
            if prev_ts is not None and args.speed > 0:
                dt = (ts - prev_ts) / args.speed
                if dt > 0:
                    time.sleep(min(dt, 0.2))
            prev_ts = ts
            cid = int(row["can_id"], 16)
            dlc = int(row["dlc"])
            flags = int(row["flags"])
            data = bytes(int(x, 16) for x in row["data_hex"].split()).ljust(8, b"\x00")
            sock.sendall(FRAME_STRUCT.pack(cid, dlc, flags, b"\x00\x00", data))
            count += 1

    sock.close()
    print(f"[HIL_REPLAY] Replayed {count} frames from {args.csv_file}")


if __name__ == "__main__":
    main()
