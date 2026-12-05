#!/usr/bin/env python3
"""
DBC-Driven CAN Signal Decoder.
Parses vehicle.dbc and decodes raw CAN frames from logs/can_bus.csv.
"""

import csv
import re
import sys


def parse_dbc(dbc_path: str):
    messages = {}
    cur_id = None
    with open(dbc_path, "r", encoding="utf-8") as f:
        for line in f:
            m = re.match(r"^\s*BO_\s+(\d+)\s+(\w+):", line)
            if m:
                cur_id = int(m.group(1))
                messages[cur_id] = {"name": m.group(2), "signals": []}
                continue
            s = re.match(r"^\s*SG_\s+(\w+)\s*:\s*(\d+)\|(\d+)@", line)
            if s and cur_id is not None:
                messages[cur_id]["signals"].append((s.group(1), int(s.group(2)), int(s.group(3))))
    return messages


def decode_frame(dbc, can_id: int, data: bytes) -> dict:
    if can_id not in dbc:
        return {}
    res = {}
    for name, start_bit, length in dbc[can_id]["signals"]:
        byte_idx = start_bit // 8
        if length == 8 and byte_idx < len(data):
            res[name] = data[byte_idx]
        elif length == 16 and byte_idx + 1 < len(data):
            res[name] = (data[byte_idx] << 8) | data[byte_idx + 1]
    return res


if __name__ == "__main__":
    dbc = parse_dbc("vehicle.dbc")
    csv_path = sys.argv[1] if len(sys.argv) > 1 else "logs/ci_bus.csv"
    with open(csv_path, "r", encoding="utf-8") as f:
        for i, row in enumerate(csv.DictReader(f)):
            if i >= 10:
                break
            cid = int(row["can_id"], 16)
            raw = bytes(int(x, 16) for x in row["data_hex"].split())
            decoded = decode_frame(dbc, cid, raw)
            if decoded:
                print(f"0x{cid:03X} ({dbc[cid]['name']}): {decoded}")
