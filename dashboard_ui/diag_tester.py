#!/usr/bin/env python3
"""
Phase 7: Diagnostic Tester (UDS over ISO-TP, Single & Multi-Frame)
Sends UDS requests on 0x7DF and waits for/reassembles ECU responses on 0x7E8.
"""

import argparse
import socket
import struct
import time

FRAME_STRUCT = struct.Struct(">IBB2s8s")
CAN_FRAME_WIRE_SIZE = 16


def send_uds_sf(sock, payload: bytes, can_id=0x7DF):
    assert 1 <= len(payload) <= 7
    data = bytes([len(payload)]) + payload + bytes(7 - len(payload))
    raw = FRAME_STRUCT.pack(can_id, 8, 0, b"\x00\x00", data)
    sock.sendall(raw)


def recv_uds_response(sock, expected_id=0x7E8, timeout_s=2.0) -> bytes:
    deadline = time.time() + timeout_s
    buf = bytearray()
    reassembled = bytearray()
    total_len = None

    while time.time() < deadline:
        sock.settimeout(max(0.05, deadline - time.time()))
        try:
            chunk = sock.recv(CAN_FRAME_WIRE_SIZE - len(buf))
            if not chunk:
                break
            buf.extend(chunk)
            if len(buf) < CAN_FRAME_WIRE_SIZE:
                continue
            can_id, dlc, _, _, data = FRAME_STRUCT.unpack(bytes(buf))
            buf.clear()
            if can_id != expected_id:
                continue

            pci = (data[0] >> 4) & 0x0F
            if pci == 0x0:
                sf_len = data[0] & 0x0F
                return bytes(data[1:1 + sf_len])
            elif pci == 0x1:
                total_len = ((data[0] & 0x0F) << 8) | data[1]
                reassembled.extend(data[2:8])
                if len(reassembled) >= total_len:
                    return bytes(reassembled[:total_len])
            elif pci == 0x2 and total_len is not None:
                rem = total_len - len(reassembled)
                take = min(7, rem)
                reassembled.extend(data[1:1 + take])
                if len(reassembled) >= total_len:
                    return bytes(reassembled[:total_len])
        except socket.timeout:
            break
    raise TimeoutError(f"Timed out waiting for UDS response on 0x{expected_id:03X}")


def main():
    parser = argparse.ArgumentParser(description="UDS Diagnostic Tester")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5000)
    args = parser.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((args.host, args.port))

    # 1. DiagnosticSessionControl (0x10 0x03)
    send_uds_sf(sock, b"\x10\x03")
    r1 = recv_uds_response(sock)
    assert r1 == b"\x50\x03", f"Unexpected 0x10 resp: {r1.hex()}"
    print(f"[DIAG_TESTER] SessionControl OK: {r1.hex(' ')}")

    # 2. ReadDataByIdentifier VIN (0x22 0xF1 0x90) -> Multi-frame ISO-TP
    send_uds_sf(sock, b"\x22\xF1\x90")
    r2 = recv_uds_response(sock)
    assert r2.startswith(b"\x62\xF1\x90"), f"Unexpected 0x22 resp: {r2.hex()}"
    print(f"[DIAG_TESTER] Multi-Frame VIN OK: {r2[3:].decode('ascii')}")

    # 3. ReadDTCInformation (0x19 0x01 0xFF)
    send_uds_sf(sock, b"\x19\x01\xFF")
    r3 = recv_uds_response(sock)
    assert r3[:2] == b"\x59\x01", f"Unexpected 0x19 resp: {r3.hex()}"
    print(f"[DIAG_TESTER] ReadDTC Count={r3[4]} OK: {r3.hex(' ')}")

    sock.close()


if __name__ == "__main__":
    main()
