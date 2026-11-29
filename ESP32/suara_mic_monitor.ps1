<#
.SYNOPSIS
    Live INMP441 Microphone Connection, Audio Cue (Chime), & Audio Queue Monitor for SUARA ESP32-S3.
#>
[CmdletBinding()]
param(
    [string]$Ip = "",
    [string]$Port = "COM10",
    [switch]$MuteAudioCue
)

$ErrorActionPreference = "Continue"
$ProjectDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$IpFile = Join-Path $ProjectDir ".last_esp32_ip.txt"

if (-not $Ip -and (Test-Path $IpFile)) {
    $Ip = (Get-Content -Path $IpFile -Raw).Trim()
}
if (-not $Ip) { $Ip = "192.168.137.130" }

function Play-ConnectedCue {
    if ($MuteAudioCue) { return }
    try {
        [Console]::Beep(880, 110)
        [Console]::Beep(1320, 150)
    } catch {}
}

function Play-DisconnectedCue {
    if ($MuteAudioCue) { return }
    try {
        [Console]::Beep(330, 180)
    } catch {}
}

function Make-VuBar {
    param($DbVal)
    $width = 32
    if ($null -eq $DbVal) { return ("." * $width) }
    $pct = ([double]$DbVal - 25.0) / 85.0
    if ($pct -lt 0) { $pct = 0 }
    if ($pct -gt 1) { $pct = 1 }
    $filled = [int][Math]::Round($pct * $width)
    return ("#" * $filled) + ("-" * ($width - $filled))
}

$prevConnected = $null
Write-Host "Starting Live INMP441 Audio & Queue Monitor (http://$Ip/api/metrics)... Press Ctrl+C to exit." -ForegroundColor Cyan

while ($true) {
    try {
        $m = Invoke-RestMethod -Uri "http://$Ip/api/metrics" -TimeoutSec 3
        $hw = $m.audio_hw
        $connected = $false
        $slot = "LEFT"
        $lNz = 0; $rNz = 0; $lPk = 0; $rPk = 0; $lHex = "0x00000000"; $rHex = "0x00000000"; $corr = 0.0; $zBlk = 0
        if ($hw) {
            $connected = [bool]$hw.mic_connected
            $slot = [string]$hw.active_slot
            $lNz = $hw.left_nonzero; $rNz = $hw.right_nonzero
            $lPk = $hw.left_peak_abs; $rPk = $hw.right_peak_abs
            $lHex = ("0x{0:X8}" -f ([uint32]$hw.raw_left0))
            $rHex = ("0x{0:X8}" -f ([uint32]$hw.raw_right0))
            $corr = [double]$hw.lag1_corr
            $zBlk = $hw.zero_blocks
        }

        if ($prevConnected -ne $connected) {
            if ($connected) { Play-ConnectedCue } elseif ($null -ne $prevConnected) { Play-DisconnectedCue }
            $prevConnected = $connected
        }

        Clear-Host
        Write-Host "========================================================================" -ForegroundColor Cyan
        Write-Host "  SUARA ESP32-S3 — LIVE INMP441 MICROPHONE & AUDIO QUEUE MONITOR" -ForegroundColor Cyan
        Write-Host "  Target: http://$Ip/   |   Pins: SCK=42, WS=40, SD=41, L/R=GND, 3V3" -ForegroundColor DarkCyan
        Write-Host "========================================================================" -ForegroundColor Cyan
        Write-Host ""
        if ($connected) {
            Write-Host "  STATUS: [ CONNECTED - INMP441 AUDIO STREAM ACTIVE ($slot SLOT) ]" -ForegroundColor Green
        } else {
            Write-Host "  STATUS: [ NO SIGNAL - INMP441 NOT DETECTED / ALL ZEROS ON SD ]" -ForegroundColor Red
        }
        Write-Host ""
        $laeqStr = if ($null -ne $m.laeq) { "{0:F1} dBA" -f $m.laeq } else { "--.- dBA" }
        $lzeqStr = if ($null -ne $m.lzeq) { "{0:F1} dBZ" -f $m.lzeq } else { "--.- dBZ" }
        $lceqStr = if ($null -ne $m.lceq) { "{0:F1} dBC" -f $m.lceq } else { "--.- dBC" }
        $dbfsStr = if ($null -ne $m.waveform_rms_dbfs) { "{0:F1} dBFS" -f $m.waveform_rms_dbfs } else { "--.- dBFS" }
        $vu = Make-VuBar -DbVal $m.laeq

        Write-Host ("  Live Level  : LAeq={0,-10} | LZeq={1,-10} | LCeq={2,-10}" -f $laeqStr, $lzeqStr, $lceqStr) -ForegroundColor White
        Write-Host ("  VU Meter    : [{0}]  RMS={1}" -f $vu, $dbfsStr) -ForegroundColor Yellow
        Write-Host ""
        Write-Host "  --- I2S Hardware & Audio Queue Diagnostics ---" -ForegroundColor Cyan
        Write-Host ("  Left  Slot  : nonzero={0,3}/512 | peak={1,8} | raw0={2}" -f $lNz, $lPk, $lHex)
        Write-Host ("  Right Slot  : nonzero={0,3}/512 | peak={1,8} | raw0={2}" -f $rNz, $rPk, $rHex)
        Write-Host ("  Signal Corr : lag1={0:F3} (real sound > 0.5) | zero_blocks={1}" -f $corr, $zBlk)
        Write-Host ("  Audio Queue : acquired={0} | lost={1} | clipped={2} | coverage={3:F1}%" -f $m.samples_acquired, $m.samples_lost, $m.samples_clipped, $m.coverage_pct)
        Write-Host ""
        if (-not $connected) {
            Write-Host "  Check: 1) VDD=3.3V (measure 3.3V on INMP441), 2) L/R->GND, 3) SCK=42 WS=40 SD=41" -ForegroundColor Yellow
        }
        Write-Host "  (Audio cue chimes automatically when INMP441 connects! Press Ctrl+C to return.)" -ForegroundColor DarkGray
    } catch {
        Write-Host "Waiting for ESP32-S3 at http://$Ip/api/metrics ($($_.Exception.Message))..." -ForegroundColor Yellow
    }
    Start-Sleep -Milliseconds 800
}
