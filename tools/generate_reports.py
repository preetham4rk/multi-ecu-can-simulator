#!/usr/bin/env python3
"""
Performance Report & Plot Generator.
Reads logs/ci_bus.csv and computes latency/utilization metrics;
generates PNG plots if matplotlib is available.
"""

import csv
import os
import sys


def main():
    csv_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join("logs", "ci_bus.csv")
    latencies = []
    utils = []
    with open(csv_path, "r", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if "latency_ms" in row and row["latency_ms"]:
                latencies.append(float(row["latency_ms"]))
            if "bus_util_pct" in row and row["bus_util_pct"]:
                utils.append(float(row["bus_util_pct"]))

    if latencies:
        avg_l = sum(latencies) / len(latencies)
        max_l = max(latencies)
        print(f"[REPORT] Frames={len(latencies)} | Avg Latency={avg_l:.3f} ms | Max Latency={max_l:.3f} ms")

    try:
        import matplotlib.pyplot as plt
        os.makedirs("reports", exist_ok=True)
        plt.figure(figsize=(8, 4))
        plt.plot(latencies, label="Frame Latency (ms)")
        plt.xlabel("Frame #")
        plt.ylabel("Latency (ms)")
        plt.title("Virtual CAN Bus Frame Latency")
        plt.legend()
        plt.tight_layout()
        plt.savefig(os.path.join("reports", "can_latency.png"))
        plt.close()
        print("[REPORT] Saved reports/can_latency.png")
    except ImportError:
        print("[REPORT] matplotlib not installed; skipping PNG plot.")


if __name__ == "__main__":
    main()
