@echo off
setlocal EnableDelayedExpansion
title SUARA ESP32-S3 Control Center
color 0B

set "PROJECT_DIR=%~dp0"
if "%PROJECT_DIR:~-1%"=="\" set "PROJECT_DIR=%PROJECT_DIR:~0,-1%"
set "IDF_PATH=C:\Espressif\frameworks\esp-idf-v5.3.2"
set "IDF_TOOLS_PATH=C:\Espressif\tools"
set "IP_FILE=%PROJECT_DIR%\.last_esp32_ip.txt"
set "DEFAULT_PORT=COM10"
for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "$p = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object; if ($p -contains 'COM10') { 'COM10' } elseif ($p.Count -gt 0) { $p[-1] } else { 'COM10' }"`) do set "DEFAULT_PORT=%%P"

:MENU
cls
set "LAST_IP=not yet detected"
if exist "%IP_FILE%" set /p LAST_IP=<"%IP_FILE%"
set "MIC_BADGE=CHECKING..."
for /f "usebackq delims=" %%M in (`powershell -NoProfile -Command "try { $ip = '%LAST_IP%'; if ($ip -match '^\d+\.\d+\.\d+\.\d+$') { $m = Invoke-RestMethod -Uri ('http://' + $ip + '/api/metrics') -TimeoutSec 2; if ($m.audio_hw -and $m.audio_hw.mic_connected) { [Console]::Beep(1046,90); Write-Output ('CONNECTED (' + $m.audio_hw.active_slot + ' SLOT)') } else { Write-Output 'NO SIGNAL (ALL ZEROS)' } } else { Write-Output 'CONNECT WI-FI FIRST' } } catch { Write-Output 'OFFLINE' }"`) do set "MIC_BADGE=%%M"

echo ========================================================================
echo   SUARA ESP32-S3 Precision Acoustic ^& Multimodal Instrument
echo   Hardware: ESP32-S3 WROOM N16R8 CAM (16 MiB Flash, 8 MiB Octal PSRAM)
echo   COM Port: %DEFAULT_PORT%   ^|   STA IP: %LAST_IP%
echo   INMP441 : %MIC_BADGE%
echo ========================================================================
echo.
echo   [1] Auto-Open SUARA Web Dashboard (http://%LAST_IP%/)
echo   [2] Live INMP441 Mic Connection, Audio Cue ^& Audio Queue Monitor
echo   [3] Auto-Connect ESP32-S3 to Laptop 2.4 GHz Mobile Hotspot (One-Click!)
echo   [4] Connect ESP32-S3 to Custom 2.4 GHz Wi-Fi Network (saves to NVS)
echo   [5] Rebuild ^& Flash Firmware to ESP32-S3 (%DEFAULT_PORT%)
echo   [6] Open Live Serial Monitor ^& Engineering Terminal (%DEFAULT_PORT%)
echo   [7] Open Documentation ^& Wiring Diagram (ESP32\docs\)
echo   [8] Run Host C++17 Verification ^& Web Checks
echo   [0] Exit
echo.
set /p "CHOICE=Select option [0-8]: "

if "%CHOICE%"=="1" goto OPEN_WEB
if "%CHOICE%"=="2" goto MIC_MON
if "%CHOICE%"=="3" goto AUTO_HOTSPOT
if "%CHOICE%"=="4" goto WIFI_CONNECT
if "%CHOICE%"=="5" goto BUILD_FLASH
if "%CHOICE%"=="6" goto SERIAL_MON
if "%CHOICE%"=="7" goto OPEN_DOCS
if "%CHOICE%"=="8" goto RUN_TESTS
if "%CHOICE%"=="0" exit /b 0
goto MENU

:OPEN_WEB
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0suara_open_dashboard.ps1" -Port "%DEFAULT_PORT%"
echo.
pause
goto MENU

:MIC_MON
echo.
"C:\Espressif\tools\python_env\idf5.3_py3.11_env\Scripts\python.exe" "%~dp0suara_mic_monitor.py" "%LAST_IP%"
goto MENU

:AUTO_HOTSPOT
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0suara_hotspot_connect.ps1" -Port "%DEFAULT_PORT%"
echo.
pause
goto MENU

:WIFI_CONNECT
echo.
set /p "COMPORT=Enter COM port [default %DEFAULT_PORT%]: "
if "%COMPORT%"=="" set "COMPORT=%DEFAULT_PORT%"
set /p "WIFI_SSID=Enter 2.4 GHz Wi-Fi SSID: "
set /p "WIFI_PASS=Enter Wi-Fi Password: "
if "%WIFI_SSID%"=="" (
    echo SSID cannot be empty.
    pause
    goto MENU
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0suara_hotspot_connect.ps1" -Port "%COMPORT%" -Ssid "%WIFI_SSID%" -Password "%WIFI_PASS%"
echo.
pause
goto MENU

:BUILD_FLASH
echo.
set /p "COMPORT=Enter COM port [default %DEFAULT_PORT%]: "
if "%COMPORT%"=="" set "COMPORT=%DEFAULT_PORT%"
echo Building and flashing SUARA firmware to %COMPORT%...
powershell -ExecutionPolicy Bypass -Command "$env:IDF_PATH='%IDF_PATH%'; $env:IDF_TOOLS_PATH='%IDF_TOOLS_PATH%'; & '%IDF_PATH%\export.ps1'; Set-Location '%PROJECT_DIR%'; idf.py build; if ($LASTEXITCODE -eq 0) { idf.py -p %COMPORT% flash }"
echo.
pause
goto MENU

:SERIAL_MON
echo.
set /p "COMPORT=Enter COM port [default %DEFAULT_PORT%]: "
if "%COMPORT%"=="" set "COMPORT=%DEFAULT_PORT%"
echo Opening ESP-IDF Monitor on %COMPORT% (Press Ctrl+] to exit)...
powershell -NoExit -ExecutionPolicy Bypass -Command "$env:IDF_PATH='%IDF_PATH%'; $env:IDF_TOOLS_PATH='%IDF_TOOLS_PATH%'; & '%IDF_PATH%\export.ps1'; Set-Location '%PROJECT_DIR%'; idf.py -p %COMPORT% monitor"
goto MENU

:OPEN_DOCS
start "" "%PROJECT_DIR%\docs"
goto MENU

:RUN_TESTS
powershell -ExecutionPolicy Bypass -File "%PROJECT_DIR%\test.ps1"
echo.
pause
goto MENU
