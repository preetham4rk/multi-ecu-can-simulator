# Multi-ECU Automotive Network Simulator

A multi-ECU automotive network simulator in **Embedded C** and **Python**, featuring a discrete-event 500 kbps Virtual CAN Bus, coupled vehicle physics, **FreeRTOS-Kernel** integration, **UDS / ISO-TP** diagnostics, **CAN Intrusion Detection (IDS)**, **DBC signal decoding**, and **live Tkinter & Web dashboards**.

## Architecture

```mermaid
flowchart LR
    ENG["Engine ECU (0x100, UDS 0x7E8)"] <--> BUS["Virtual CAN Broker (500 kbps, Bit Arbitration)"]
    ABS["ABS ECU (0x200, UDS 0x7E9)"] <--> BUS
    TRN["Transmission ECU (0x300, UDS 0x7EA)"] <--> BUS
    DSH["Dashboard ECU (0x400)"] <--> BUS
    IDS["IDS Security ECU"] <--> BUS
    DIAG["UDS Tester / Fault Injector (0x7DF / 0x700)"] <--> BUS
    UI["Tkinter & Web Dashboards"] <--> BUS
```

## Quick Start (Windows)

```powershell
# 1. Build all ECUs
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 2. Run C unit tests & full integration + fault-recovery tests
python tests\test_runner.py
python tests\fault_recovery_test.py

# 3. Decode CAN log using vehicle.dbc
python tools\dbc_decoder.py logs\ci_bus.csv
```
