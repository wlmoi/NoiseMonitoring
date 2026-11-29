<#
.SYNOPSIS
    Attach serial monitor / interactive SUARA engineering console to ESP32-S3.
#>
[CmdletBinding()]
param(
    [string]$Port = "",
    [int]$Baud = 115200,
    [string]$IdfPath = ""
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
    $argsList += @("-b", "$Baud", "monitor")
    & idf.py @argsList
} finally {
    Pop-Location
}
