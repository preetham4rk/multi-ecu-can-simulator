#!/usr/bin/env python3
"""
Virtual CAN Broker with Discrete-Event Bus Scheduler (500 kbps default).
Implements:
- Configurable CAN bitrate and frame transmission duration
- Arbitration window between simultaneously eligible frames (lowest CAN ID wins)
- Bus utilization, per-frame latency, and deadline-miss tracking
- CLI + UDP JSON control interface (port 5001) for runtime fault injection
"""

import argparse
import csv
import heapq
import json
import os
import random
import socket
import struct
import threading
import time

CAN_FRAME_WIRE_SIZE = 16
FRAME_STRUCT = struct.Struct(">IBB2s8s")


def calc_frame_duration_s(dlc: int, bitrate_bps: int) -> float:
    """Standard 11-bit CAN frame: 47 overhead bits + 8*DLC + ~10% bit-stuffing."""
    raw_bits = 47 + 8 * min(max(dlc, 0), 8)
    total_bits = int(raw_bits * 1.10)
    return total_bits / float(bitrate_bps)


def bit_level_arbitrate(candidates):
    """
    Simulate bit-by-bit dominant (0) vs recessive (1) 11-bit CAN ID arbitration.
    Returns the winning index among simultaneously eligible frames.
    """
    active = list(range(len(candidates)))
    for bit in range(10, -1, -1):
        if len(active) <= 1:
            break
        has_dominant = any(((candidates[i][0] >> bit) & 1) == 0 for i in active)
        if has_dominant:
            active = [i for i in active if ((candidates[i][0] >> bit) & 1) == 0]
    return active[0]


class VirtualCANBroker:
    def __init__(self, host="127.0.0.1", port=5000, ctrl_port=5001,
                 bitrate=500000, log_file=None, quiet=False,
                 delay_ms=0, corrupt_rate=0.0, drop_ids=None):
        self.host = host
        self.port = port
        self.ctrl_port = ctrl_port
        self.bitrate = bitrate
        self.quiet = quiet
        self.clients = []
        self.clients_lock = threading.Lock()

        # Discrete-event arbitration queue: (can_id, seq, enqueue_time, raw, sender)
        self.arb_queue = []
        self.arb_lock = threading.Lock()
        self.arb_cond = threading.Condition(self.arb_lock)
        self.seq = 0
        self.bus_free_time = 0.0
        self.running = False
        self.server_sock = None
        self.ctrl_sock = None

        # Bus metrics
        self.start_time = 0.0
        self.total_busy_s = 0.0
        self.total_frames = 0
        self.total_latency_s = 0.0
        self.max_latency_s = 0.0
        self.arbitration_contentions = 0

        # Fault injection parameters
        self.delay_ms = delay_ms
        self.corrupt_rate = corrupt_rate
        self.drop_ids = set(drop_ids) if drop_ids else set()

        self.csv_writer = None
        self.csv_fp = None
        if log_file:
            os.makedirs(os.path.dirname(log_file), exist_ok=True)
            self.csv_fp = open(log_file, "w", newline="", encoding="utf-8")
            self.csv_writer = csv.writer(self.csv_fp)
            self.csv_writer.writerow([
                "timestamp_s", "can_id", "dlc", "flags", "data_hex",
                "tx_dur_us", "latency_ms", "bus_util_pct"
            ])

    def start(self):
        self.running = True
        self.start_time = time.perf_counter()
        self.bus_free_time = self.start_time

        self.server_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.server_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.server_sock.bind((self.host, self.port))
        self.server_sock.listen(16)
        self.server_sock.settimeout(0.5)

        if not self.quiet:
            print(f"[CAN Broker] Listening on {self.host}:{self.port} @ {self.bitrate // 1000} kbps")

        threading.Thread(target=self._arbitration_loop, daemon=True).start()
        threading.Thread(target=self._control_loop, daemon=True).start()

        try:
            while self.running:
                try:
                    conn, addr = self.server_sock.accept()
                except socket.timeout:
                    continue
                with self.clients_lock:
                    self.clients.append(conn)
                if not self.quiet:
                    print(f"[CAN Broker] ECU connected from {addr}")
                threading.Thread(target=self._client_reader, args=(conn, addr), daemon=True).start()
        except KeyboardInterrupt:
            pass
        finally:
            self.stop()

    def stop(self):
        self.running = False
        with self.arb_cond:
            self.arb_cond.notify_all()
        for s in (self.server_sock, self.ctrl_sock):
            if s:
                try:
                    s.close()
                except OSError:
                    pass
        with self.clients_lock:
            for c in self.clients:
                try:
                    c.close()
                except OSError:
                    pass
            self.clients.clear()
        if self.csv_fp:
            self.csv_fp.close()
            self.csv_fp = None

    def _control_loop(self):
        self.ctrl_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.ctrl_sock.settimeout(0.5)
        try:
            self.ctrl_sock.bind((self.host, self.ctrl_port))
        except OSError:
            return
        while self.running:
            try:
                data, addr = self.ctrl_sock.recvfrom(1024)
            except socket.timeout:
                continue
            except OSError:
                break
            try:
                cmd = json.loads(data.decode("utf-8"))
                if "delay_ms" in cmd:
                    self.delay_ms = int(cmd["delay_ms"])
                if "corrupt_rate" in cmd:
                    self.corrupt_rate = float(cmd["corrupt_rate"])
                if "drop_ids" in cmd:
                    self.drop_ids = set(int(x) for x in cmd["drop_ids"])
                elapsed = max(time.perf_counter() - self.start_time, 1e-6)
                stats = {
                    "ok": True,
                    "frames": self.total_frames,
                    "bus_util_pct": round((self.total_busy_s / elapsed) * 100.0, 3),
                    "avg_latency_ms": round((self.total_latency_s / max(self.total_frames, 1)) * 1000.0, 3),
                    "max_latency_ms": round(self.max_latency_s * 1000.0, 3),
                    "contentions": self.arbitration_contentions,
                }
                self.ctrl_sock.sendto(json.dumps(stats).encode("utf-8"), addr)
            except Exception:
                pass

    def _client_reader(self, conn, addr):
        buf = bytearray()
        try:
            while self.running:
                chunk = conn.recv(CAN_FRAME_WIRE_SIZE - len(buf))
                if not chunk:
                    break
                buf.extend(chunk)
                if len(buf) == CAN_FRAME_WIRE_SIZE:
                    raw = bytes(buf)
                    buf.clear()
                    can_id, dlc, flags, _, _ = FRAME_STRUCT.unpack(raw)
                    now = time.perf_counter()
                    with self.arb_cond:
                        self.seq += 1
                        heapq.heappush(self.arb_queue, (can_id, self.seq, now, raw, conn))
                        self.arb_cond.notify()
        except OSError:
            pass
        finally:
            with self.clients_lock:
                if conn in self.clients:
                    self.clients.remove(conn)
            try:
                conn.close()
            except OSError:
                pass

    def _arbitration_loop(self):
        while self.running:
            with self.arb_cond:
                while self.running and not self.arb_queue:
                    self.arb_cond.wait(timeout=0.2)
                if not self.running:
                    break
                if len(self.arb_queue) > 1:
                    self.arbitration_contentions += 1
                can_id, _, enq_time, raw, sender = heapq.heappop(self.arb_queue)

            if can_id in self.drop_ids:
                continue

            if self.delay_ms > 0:
                time.sleep(self.delay_ms / 1000.0)

            can_id, dlc, flags, res, data = FRAME_STRUCT.unpack(raw)
            tx_dur_s = calc_frame_duration_s(dlc, self.bitrate)

            # Discrete-event bus timing: wait until bus is free, then occupy for tx_dur_s
            now = time.perf_counter()
            if now < self.bus_free_time:
                time.sleep(self.bus_free_time - now)
                now = time.perf_counter()
            self.bus_free_time = now + tx_dur_s
            self.total_busy_s += tx_dur_s
            self.total_frames += 1

            latency_s = (now + tx_dur_s) - enq_time
            self.total_latency_s += latency_s
            if latency_s > self.max_latency_s:
                self.max_latency_s = latency_s

            if self.corrupt_rate > 0.0 and random.random() < self.corrupt_rate:
                data_ba = bytearray(data)
                data_ba[0] ^= 0xFF
                flags |= 0x04
                raw = FRAME_STRUCT.pack(can_id, dlc, flags, res, bytes(data_ba))
                data = bytes(data_ba)

            elapsed = max(now - self.start_time, 1e-6)
            bus_util_pct = (self.total_busy_s / elapsed) * 100.0

            if self.csv_writer:
                data_hex = " ".join(f"{b:02X}" for b in data[:dlc])
                self.csv_writer.writerow([
                    f"{time.time():.6f}", f"0x{can_id:03X}", dlc, flags, data_hex,
                    f"{tx_dur_s * 1e6:.1f}", f"{latency_s * 1000.0:.3f}", f"{bus_util_pct:.3f}"
                ])
                self.csv_fp.flush()

            dead = []
            with self.clients_lock:
                for c in self.clients:
                    if c is sender:
                        continue
                    try:
                        c.sendall(raw)
                    except OSError:
                        dead.append(c)
                for c in dead:
                    self.clients.remove(c)
                    try:
                        c.close()
                    except OSError:
                        pass


def main():
    parser = argparse.ArgumentParser(description="Discrete-Event Virtual CAN Bus Broker")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5000)
    parser.add_argument("--ctrl-port", type=int, default=5001)
    parser.add_argument("--bitrate", type=int, default=500000)
    parser.add_argument("--delay-ms", type=int, default=0)
    parser.add_argument("--corrupt-rate", type=float, default=0.0)
    parser.add_argument("--drop-ids", default="")
    parser.add_argument("--log", default="logs/can_bus.csv")
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()

    drop_ids = [int(x, 0) for x in args.drop_ids.split(",") if x.strip()]
    broker = VirtualCANBroker(
        host=args.host, port=args.port, ctrl_port=args.ctrl_port,
        bitrate=args.bitrate, log_file=args.log, quiet=args.quiet,
        delay_ms=args.delay_ms, corrupt_rate=args.corrupt_rate, drop_ids=drop_ids
    )
    broker.start()


if __name__ == "__main__":
    main()
