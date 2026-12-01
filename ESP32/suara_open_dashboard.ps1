<#
.SYNOPSIS
    Auto-detect live ESP32-S3 SUARA IP address and open the Web Dashboard.
#>
[CmdletBinding()]
param(
    [string]$Port = ""
)

$ErrorActionPreference = "Continue"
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
    return ""
}

function Query-Esp32StaIp {
    param([string]$ComPort)
    if (-not $ComPort) { return "" }
    $sp = $null
    try {
        $sp = New-Object System.IO.Ports.SerialPort
        $sp.PortName = $ComPort
        $sp.BaudRate = 115200
        $sp.ReadTimeout = 300
        $sp.WriteTimeout = 500
        $sp.DtrEnable = $false
        $sp.RtsEnable = $false
        $sp.Open()
        Start-Sleep -Milliseconds 150
        try { $null = $sp.ReadExisting() } catch {}
        $sp.Write("wifi status`r`n")
        Start-Sleep -Milliseconds 900
        $resp = ""
        try { $resp = $sp.ReadExisting() } catch {}
        $m = [regex]::Match($resp, '"sta_ip":"(\d+\.\d+\.\d+\.\d+)"')
        if ($m.Success -and $m.Groups[1].Value -ne "0.0.0.0") {
            return $m.Groups[1].Value
        }
    } catch {
        Write-Host "Could not query $ComPort ($($_.Exception.Message))" -ForegroundColor Yellow
    } finally {
        if ($sp -and $sp.IsOpen) { $sp.Close() }
        if ($sp) { $sp.Dispose() }
    }
    return ""
}

$resolvedPort = Resolve-ComPort -Requested $Port
if ($resolvedPort) {
    Write-Host "Querying live ESP32-S3 IP on $resolvedPort..." -ForegroundColor Cyan
    $liveIp = Query-Esp32StaIp -ComPort $resolvedPort
    if ($liveIp) {
        Set-Content -Path $IpFile -Value $liveIp -NoNewline
        $url = "http://$liveIp/"
        Write-Host "ESP32-S3 Wi-Fi STA IP detected: $url" -ForegroundColor Green
        Start-Process $url
        exit 0
    }
}

if (Test-Path $IpFile) {
    $savedIp = (Get-Content -Path $IpFile -Raw).Trim()
    if ($savedIp -and $savedIp -ne "0.0.0.0") {
        $url = "http://$savedIp/"
        Write-Host "Using last saved ESP32-S3 IP: $url" -ForegroundColor Yellow
        Start-Process $url
        exit 0
    }
}

Write-Host "ESP32-S3 has no Wi-Fi STA IP yet (currently in SoftAP mode)." -ForegroundColor Yellow
Write-Host "  - Option A: Run Option [3] in SUARA Control Center to connect ESP32-S3 to your 2.4 GHz Mobile Hotspot."
Write-Host "  - Option B: Connect this PC's Wi-Fi to 'SUARA-ESP32S3-AP' (password: suara-config), then open http://192.168.4.1/"
Write-Host "Opening http://192.168.4.1/ ..." -ForegroundColor Cyan
Start-Process "http://192.168.4.1/"
