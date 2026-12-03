<#
.SYNOPSIS
    Compile (and optionally upload) SUARA_ESP32S3_V7 Arduino sketch via bundled arduino-cli.
#>
[CmdletBinding()]
param(
    [switch]$Upload,
    [string]$Port = ""
)

$ErrorActionPreference = "Stop"
$ArduinoDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$SketchDir  = Join-Path $ArduinoDir "SUARA_ESP32S3_V7"
$BuildDir   = Join-Path $ArduinoDir "build_suara_v7"

$cliCandidates = @(
    "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe",
    "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
)
$cli = $cliCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $cli) {
    $cmd = Get-Command arduino-cli -ErrorAction SilentlyContinue
    if ($cmd) { $cli = $cmd.Source }
}
if (-not $cli) {
    throw "arduino-cli.exe not found. Open SUARA_ESP32S3_V7.ino directly in Arduino IDE."
}

# Exact ESP32-S3 WROOM N16R8 CAM FQBN (16MB QIO Flash, OPI PSRAM, 9.9MB FS, USB CDC)
$fqbn = "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240"

Write-Host "Using arduino-cli: $cli" -ForegroundColor Cyan
Write-Host "Target FQBN      : $fqbn" -ForegroundColor Cyan

& $cli compile --fqbn $fqbn --output-dir $BuildDir $SketchDir
if ($LASTEXITCODE -ne 0) {
    throw "Arduino compile failed with exit code $LASTEXITCODE"
}
Write-Host "Arduino sketch compiled successfully! Binaries in: $BuildDir" -ForegroundColor Green

if ($Upload) {
    if (-not $Port) {
        throw "Specify -Port COMx when using -Upload (e.g., .\compile_arduino.ps1 -Upload -Port COM5)."
    }
    & $cli upload --fqbn $fqbn -p $Port --input-dir $BuildDir $SketchDir
    if ($LASTEXITCODE -ne 0) {
        throw "Arduino upload failed with exit code $LASTEXITCODE"
    }
    Write-Host "Uploaded successfully to $Port!" -ForegroundColor Green
}
