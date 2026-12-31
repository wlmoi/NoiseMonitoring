<#
.SYNOPSIS
    1-Klik Compile & Upload firmware final SONOMETRI B200 (SONOMETRI_FINAL) ke ESP32-S3 N16R8.
.EXAMPLE
    .\upload_sonometri.ps1
    .\upload_sonometri.ps1 -Upload -Port COM11
    .\upload_sonometri.ps1 -Upload -FlashOnly -Port COM13
    .\upload_sonometri.ps1 -Upload -Port COM10 -UsbOtg
#>
[CmdletBinding()]
param(
    [switch]$Upload,
    [switch]$FlashOnly,
    [string]$Port = "",
    [switch]$UsbOtg
)

$ErrorActionPreference = "Stop"
$BaseDir   = Split-Path -Parent $MyInvocation.MyCommand.Path
$SketchDir = Join-Path $BaseDir "SONOMETRI_FINAL"
$BuildDir  = Join-Path $env:TEMP "sonometri_final_build"

$cliCandidates = @(
    "D:\NoiseMonitoring\arduino-ide_2.3.11_Windows_64bit\resources\app\lib\backend\resources\arduino-cli.exe",
    "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe",
    "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
)
$cli = $cliCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $cli) {
    $cmd = Get-Command arduino-cli -ErrorAction SilentlyContinue
    if ($cmd) { $cli = $cmd.Source }
}
if (-not $cli) {
    throw "arduino-cli.exe tidak ditemukan. Buka SONOMETRI_FINAL\SONOMETRI_FINAL.ino langsung di Arduino IDE 2.x (lihat howto.md)."
}

$cdcMode = if ($UsbOtg) { "cdc" } else { "default" }
$fqbn = "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=$cdcMode,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240"

Write-Host "arduino-cli : $cli" -ForegroundColor Cyan
Write-Host "Sketch      : $SketchDir" -ForegroundColor Cyan
Write-Host "FQBN        : $fqbn" -ForegroundColor Cyan

if (-not $FlashOnly) {
    & $cli compile --fqbn $fqbn --output-dir $BuildDir $SketchDir
    if ($LASTEXITCODE -ne 0) {
        throw "Compile gagal (exit code $LASTEXITCODE)."
    }
    Write-Host "Compile SONOMETRI_FINAL SUKSES (0 error)!" -ForegroundColor Green
} else {
    if (-not (Test-Path (Join-Path $BuildDir "SONOMETRI_FINAL.ino.bin"))) {
        throw "Binary cache tidak ditemukan di $BuildDir. Jalankan compile dulu tanpa -FlashOnly."
    }
    Write-Host "Mode -FlashOnly: langsung upload binary cache (~15 detik) tanpa compile ulang..." -ForegroundColor Yellow
}

if ($Upload) {
    if (-not $Port) {
        throw "Sertakan -Port COMx saat memakai -Upload (contoh: .\upload_sonometri.ps1 -Upload -Port COM11)."
    }
    & $cli upload --fqbn $fqbn -p $Port --input-dir $BuildDir $SketchDir
    if ($LASTEXITCODE -ne 0) {
        throw "Upload ke $Port gagal (exit code $LASTEXITCODE)."
    }
    Write-Host "Upload SONOMETRI_FINAL ke $Port BERHASIL!" -ForegroundColor Green
}
