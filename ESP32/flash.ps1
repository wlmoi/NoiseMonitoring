<#
.SYNOPSIS
    Flash SUARA firmware to ESP32-S3 over USB Serial/JTAG or UART.
#>
[CmdletBinding()]
param(
    [string]$Port = "",
    [int]$Baud = 921600,
    [string]$IdfPath = "",
    [switch]$Monitor
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) {
    & (Join-Path $ProjectRoot "setup.ps1") -IdfPath $IdfPath -SkipTarget
}

Push-Location $ProjectRoot
try {
    $argsList = @()
    if ($Port) { $argsList += @("-p", $Port) }
    $argsList += @("-b", "$Baud", "flash")
    if ($Monitor) { $argsList += "monitor" }
    Write-Host "Executing: idf.py $($argsList -join ' ')" -ForegroundColor Cyan
    & idf.py @argsList
} finally {
    Pop-Location
}
