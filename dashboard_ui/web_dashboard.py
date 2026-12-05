#!/usr/bin/env python3
"""
Lightweight Browser Live Telemetry Server (http://127.0.0.1:8080).
Streams live CAN bus telemetry to any browser with zero external dependencies.
"""

import json
import socket
import struct
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer

FRAME_STRUCT = struct.Struct(">IBB2s8s")
STATE = {"rpm": 0, "speed": 0, "gear": "N", "temp": 25, "abs": 0}

HTML = """<!doctype html>
<html><head><title>Multi-ECU Live Telemetry</title>
<style>body{font-family:sans-serif;background:#111;color:#eee;padding:24px}
.card{background:#222;padding:16px;border-radius:8px;max-width:480px}</style></head>
<body><h2>Multi-ECU Live Telemetry</h2><div class="card" id="out">Connecting...</div>
<script>
setInterval(async()=>{
  const r = await fetch('/api/state'); const s = await r.json();
  document.getElementById('out').innerHTML =
    `<p><b>RPM:</b> ${s.rpm}</p><p><b>Speed:</b> ${s.speed} km/h</p>` +
    `<p><b>Gear:</b> ${s.gear}</p><p><b>Temp:</b> ${s.temp} C</p><p><b>ABS:</b> ${s.abs?'ACTIVE':'OK'}</p>`;
}, 150);
</script></body></html>"""


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/api/state":
            body = json.dumps(STATE).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(HTML.encode("utf-8"))

    def log_message(self, *args):
        pass


def can_listener():
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect(("127.0.0.1", 5000))
    buf = bytearray()
    while True:
        chunk = sock.recv(16 - len(buf))
        if not chunk:
            break
        buf.extend(chunk)
        if len(buf) == 16:
            cid, dlc, _, _, data = FRAME_STRUCT.unpack(bytes(buf))
            buf.clear()
            if cid == 0x100 and dlc >= 3:
                STATE["rpm"] = (data[0] << 8) | data[1]
                STATE["temp"] = data[2]
            elif cid == 0x200 and dlc >= 7:
                STATE["speed"] = data[4]
                STATE["abs"] = data[6]
            elif cid == 0x300 and dlc >= 1:
                STATE["gear"] = "N" if data[0] == 0 else str(data[0])


if __name__ == "__main__":
    threading.Thread(target=can_listener, daemon=True).start()
    print("[WEB_UI] Serving live telemetry at http://127.0.0.1:8080")
    HTTPServer(("127.0.0.1", 8080), Handler).serve_forever()
