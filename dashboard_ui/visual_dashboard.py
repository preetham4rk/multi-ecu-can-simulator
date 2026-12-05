#!/usr/bin/env python3
"""
Visual Monitoring Dashboard (Tkinter) for Multi-ECU Automotive Network Simulator.
Displays RPM, Vehicle Speed, Gear, 4 Wheel Speeds, ABS Status, Engine Temp Graph,
CAN Communication Status, and ECU Health.
"""

import socket
import struct
import threading
import tkinter as tk
from collections import deque

FRAME_STRUCT = struct.Struct(">IBB2s8s")
CAN_FRAME_WIRE_SIZE = 16


class VisualDashboard:
    def __init__(self, host="127.0.0.1", port=5000):
        self.host = host
        self.port = port
        self.root = tk.Tk()
        self.root.title("Multi-ECU Automotive Network Simulator")
        self.root.geometry("760x480")
        self.root.configure(bg="#1e1e2e")

        self.state = {
            "rpm": 0, "speed": 0, "gear": "N", "temp": 25,
            "wheels": [0, 0, 0, 0], "abs": 0, "comm_to": 0,
            "bus_util": 0.0, "dtcs": "None"
        }
        self.temp_history = deque([25] * 60, maxlen=60)
        self.running = True

        self._build_ui()
        threading.Thread(target=self._can_listener, daemon=True).start()
        self._refresh_ui()

    def _build_ui(self):
        hdr = tk.Label(self.root, text="Multi-ECU Live Vehicle Dashboard",
                       font=("Segoe UI", 16, "bold"), fg="#cdd6f4", bg="#1e1e2e")
        hdr.pack(pady=8)

        self.lbl_main = tk.Label(self.root, text="", font=("Consolas", 14, "bold"),
                                 fg="#a6e3a1", bg="#313244", padx=16, pady=10)
        self.lbl_main.pack(fill="x", padx=20, pady=6)

        self.lbl_wheels = tk.Label(self.root, text="", font=("Consolas", 12),
                                   fg="#89b4fa", bg="#313244", padx=16, pady=8)
        self.lbl_wheels.pack(fill="x", padx=20, pady=6)

        self.lbl_status = tk.Label(self.root, text="", font=("Consolas", 12),
                                   fg="#f9e2af", bg="#313244", padx=16, pady=8)
        self.lbl_status.pack(fill="x", padx=20, pady=6)

        self.canvas = tk.Canvas(self.root, width=700, height=180, bg="#181825", highlightthickness=0)
        self.canvas.pack(padx=20, pady=10)

    def _can_listener(self):
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            sock.connect((self.host, self.port))
            sock.settimeout(0.5)
        except OSError:
            return
        buf = bytearray()
        while self.running:
            try:
                chunk = sock.recv(CAN_FRAME_WIRE_SIZE - len(buf))
                if not chunk:
                    break
                buf.extend(chunk)
                if len(buf) == CAN_FRAME_WIRE_SIZE:
                    can_id, dlc, _, _, data = FRAME_STRUCT.unpack(bytes(buf))
                    buf.clear()
                    if can_id == 0x100 and dlc >= 6:
                        self.state["rpm"] = (data[0] << 8) | data[1]
                        self.state["temp"] = data[2]
                        self.temp_history.append(data[2])
                    elif can_id == 0x200 and dlc >= 8:
                        self.state["wheels"] = list(data[0:4])
                        self.state["speed"] = data[4]
                        self.state["abs"] = data[6]
                    elif can_id == 0x300 and dlc >= 1:
                        self.state["gear"] = "N" if data[0] == 0 else str(data[0])
                    elif can_id == 0x400 and dlc >= 2:
                        self.state["comm_to"] = data[1]
            except socket.timeout:
                continue
            except OSError:
                break
        sock.close()

    def _refresh_ui(self):
        s = self.state
        self.lbl_main.config(text=f"RPM: {s['rpm']:4d}   |   SPEED: {s['speed']:3d} km/h   |   GEAR: {s['gear']}")
        w = s["wheels"]
        self.lbl_wheels.config(text=f"Wheels (km/h) -> FL:{w[0]:3d}  FR:{w[1]:3d}  RL:{w[2]:3d}  RR:{w[3]:3d}")
        abs_txt = "ACTIVE" if s["abs"] else "OK"
        eng_h = "TIMEOUT" if (s["comm_to"] & 0x01) else "OK"
        abs_h = "TIMEOUT" if (s["comm_to"] & 0x02) else "OK"
        trn_h = "TIMEOUT" if (s["comm_to"] & 0x04) else "OK"
        self.lbl_status.config(
            text=f"Temp: {s['temp']}C | ABS: {abs_txt} | Health[ENG:{eng_h} ABS:{abs_h} TRN:{trn_h}] | DTCs: {s['dtcs']}"
        )

        self.canvas.delete("all")
        self.canvas.create_text(10, 12, anchor="nw", text="Engine Coolant Temp (C)", fill="#cdd6f4", font=("Segoe UI", 10))
        pts = list(self.temp_history)
        if len(pts) > 1:
            coords = []
            for i, val in enumerate(pts):
                x = 10 + i * (680 / (len(pts) - 1))
                y = 170 - min(max(val, 20), 140)
                coords.extend([x, y])
            self.canvas.create_line(*coords, fill="#f38ba8", width=2)

        if self.running:
            self.root.after(100, self._refresh_ui)

    def run(self):
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)
        self.root.mainloop()

    def _on_close(self):
        self.running = False
        self.root.destroy()


if __name__ == "__main__":
    VisualDashboard().run()
