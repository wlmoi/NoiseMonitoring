<#
.SYNOPSIS
    Switch Windows Mobile Hotspot to 2.4 GHz (when -Ssid omitted) and connect ESP32-S3 SUARA over Serial,
    persist credentials to NVS, wait for DHCP IP, save IP, and open the live Web Dashboard.
#>
[CmdletBinding()]
param(
    [string]$Port = "",
    [string]$Ssid = "",
    [string]$Password = "",
    [switch]$NoBrowser
)

$ErrorActionPreference = "Stop"
$ProjectDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$IpFile = Join-Path $ProjectDir ".last_esp32_ip.txt"

function Resolve-ComPort {
    param([string]$Requested)
    if ($Requested -and $Requested.Trim() -ne "") {
        return $Requested.Trim()
    }
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    if ($ports -contains "COM10") { return "COM10" }
    if ($ports.Count -gt 0) { return $ports[-1] }
    throw "No serial COM port detected. Plug in the ESP32-S3 USB-C cable and try again."
}

function Ensure-Hotspot24Ghz {
    Add-Type -AssemblyName System.Runtime.WindowsRuntime
    $connProfile = [Windows.Networking.Connectivity.NetworkInformation,Windows.Networking.Connectivity,ContentType=WindowsRuntime]::GetInternetConnectionProfile()
    if (-not $connProfile) {
        throw "No active internet connection profile found for Windows Mobile Hotspot. Use Option [4] for custom 2.4 GHz Wi-Fi."
    }
    $tm = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager,Windows.Networking.NetworkOperators,ContentType=WindowsRuntime]::CreateFromConnectionProfile($connProfile)
    $cfg = $tm.GetCurrentAccessPointConfiguration()

    Write-Host "Windows Mobile Hotspot SSID: $($cfg.Ssid)" -ForegroundColor Cyan
    Write-Host "Current Hotspot Band: $($cfg.Band) | State: $($tm.TetheringOperationalState)"

    $band24 = [Windows.Networking.NetworkOperators.TetheringWiFiBand]::TwoPointFourGigahertz
    $stateOn = [Windows.Networking.NetworkOperators.TetheringOperationalState]::On

    if ($cfg.Band -ne $band24) {
        Write-Host "Switching Mobile Hotspot band to 2.4 GHz (required for ESP32-S3)..." -ForegroundColor Yellow
        try {
            $cfg.Band = $band24
            $null = $tm.ConfigureAccessPointAsync($cfg)
            Start-Sleep -Seconds 2
            if ($tm.TetheringOperationalState -eq $stateOn) {
                $null = $tm.StopTetheringAsync()
                Start-Sleep -Seconds 3
            }
            $null = $tm.StartTetheringAsync()
            Start-Sleep -Seconds 4
        } catch {
            Write-Warning "Could not switch Hotspot band automatically ($($_.Exception.Message)). Ensure Mobile Hotspot Band is set to 2.4 GHz in Windows Settings."
        }
    } elseif ($tm.TetheringOperationalState -ne $stateOn) {
        Write-Host "Starting Windows Mobile Hotspot (2.4 GHz)..." -ForegroundColor Yellow
        try {
            $null = $tm.StartTetheringAsync()
            Start-Sleep -Seconds 4
        } catch {
            Write-Warning "Could not start Mobile Hotspot automatically ($($_.Exception.Message))."
        }
    }

    $cfgFinal = $tm.GetCurrentAccessPointConfiguration()
    Write-Host "Hotspot Ready -> SSID: $($cfgFinal.Ssid) | Band: $($cfgFinal.Band) | State: $($tm.TetheringOperationalState)" -ForegroundColor Green
    return @{
        Ssid = [string]$cfgFinal.Ssid
        Password = [string]$cfgFinal.Passphrase
    }
}

$resolvedPort = Resolve-ComPort -Requested $Port
Write-Host "Using ESP32-S3 COM port: $resolvedPort" -ForegroundColor Cyan

if (-not $Ssid) {
    $hs = Ensure-Hotspot24Ghz
    $Ssid = $hs.Ssid
    $Password = $hs.Password
}

if (-not $Ssid) {
    throw "Wi-Fi SSID is empty. Aborting."
}

$sp = $null
$assignedIp = ""
try {
    $sp = New-Object System.IO.Ports.SerialPort
    $sp.PortName = $resolvedPort
    $sp.BaudRate = 115200
    $sp.ReadTimeout = 300
    $sp.WriteTimeout = 1000
    $sp.DtrEnable = $false
    $sp.RtsEnable = $false
    $sp.Open()

    Start-Sleep -Milliseconds 200
    try { $null = $sp.ReadExisting() } catch {}

    # Send credentials cleanly without echoing password to console
    Write-Host "Sending 'wifi connect' for SSID '$Ssid' and persisting to NVS ('wifi save')..." -ForegroundColor Cyan
    $safeSsid = $Ssid.Replace('"', '')
    $safePass = $Password.Replace('"', '')
    $sp.Write("wifi connect `"$safeSsid`" `"$safePass`"`r`n")
    Start-Sleep -Milliseconds 1200
    try { $null = $sp.ReadExisting() } catch {}

    $sp.Write("wifi save`r`n")
    Start-Sleep -Milliseconds 800
    try {
        $saveOut = $sp.ReadExisting()
        if ($saveOut) { Write-Host ($saveOut.Trim()) -ForegroundColor DarkGray }
    } catch {}

    Write-Host "Waiting for ESP32-S3 to obtain DHCP IP (up to 18s)..." -ForegroundColor Cyan
    for ($attempt = 1; $attempt -le 12; $attempt++) {
        Start-Sleep -Milliseconds 1500
        $sp.Write("wifi status`r`n")
        Start-Sleep -Milliseconds 400
        $buf = ""
        try { $buf = $sp.ReadExisting() } catch {}
        $m = [regex]::Match($buf, '"sta_ip":"(\d+\.\d+\.\d+\.\d+)"')
        if ($m.Success -and $m.Groups[1].Value -ne "0.0.0.0") {
            $assignedIp = $m.Groups[1].Value
            break
        }
        Write-Host "  [$attempt/12] Connecting..." -ForegroundColor DarkGray
    }

    if ($assignedIp) {
        Set-Content -Path $IpFile -Value $assignedIp -NoNewline
        $url = "http://$assignedIp/"
        Write-Host ""
        Write-Host "========================================================" -ForegroundColor Green
        Write-Host "  SUARA ESP32-S3 CONNECTED & SAVED TO NVS (AUTO-CONNECT)" -ForegroundColor Green
        Write-Host "  Dashboard URL: $url" -ForegroundColor Green
        Write-Host "========================================================" -ForegroundColor Green
        if (-not $NoBrowser) {
            Start-Process $url
        }
    } else {
        Write-Warning "ESP32-S3 did not obtain a STA IP within 18 seconds."
        Write-Host "Running 2.4 GHz Wi-Fi scan on ESP32-S3 to verify visible networks..." -ForegroundColor Yellow
        $sp.Write("wifi scan`r`n")
        Start-Sleep -Seconds 4
        try { Write-Host ($sp.ReadExisting()) } catch {}
        Write-Host "Tip: ESP32-S3 only supports 2.4 GHz Wi-Fi. Check Windows Settings -> Network & Internet -> Mobile hotspot -> Band = 2.4 GHz." -ForegroundColor Yellow
    }
} finally {
    if ($sp -and $sp.IsOpen) { $sp.Close() }
    if ($sp) { $sp.Dispose() }
}
