# Build script for Multi-ECU Automotive Network Simulator
$ErrorActionPreference = "Stop"
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH

New-Item -ItemType Directory -Force -Path build | Out-Null

$COMMON = @("common\can_frame.c", "common\can_client.c")
$CFLAGS = @("-Wall", "-Wextra", "-O2", "-Icommon")
$LIBS = @("-lws2_32")

Write-Host "Building engine_ecu..."
& gcc @CFLAGS ecus\engine_ecu.c @COMMON common\uds_isotp.c -o build\engine_ecu.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building abs_ecu..."
& gcc @CFLAGS ecus\abs_ecu.c @COMMON common\uds_isotp.c -o build\abs_ecu.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building transmission_ecu..."
& gcc @CFLAGS ecus\transmission_ecu.c @COMMON common\uds_isotp.c -o build\transmission_ecu.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building dashboard_ecu..."
& gcc @CFLAGS ecus\dashboard_ecu.c @COMMON -o build\dashboard_ecu.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building rtos_ecu_demo..."
& gcc @CFLAGS ecus\rtos_ecu_demo.c @COMMON common\rtos_sim.c -o build\rtos_ecu_demo.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building ids_ecu..."
& gcc @CFLAGS ecus\ids_ecu.c @COMMON -o build\ids_ecu.exe @LIBS
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Build succeeded!" -ForegroundColor Green
