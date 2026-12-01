<#
.SYNOPSIS
    Build SUARA firmware for ESP32-S3 WROOM N16R8 CAM.
#>
[CmdletBinding()]
param(
    [string]$IdfPath = "",
    [switch]$Clean,
    [switch]$SizeReport,
    [switch]$SkipWebPack
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) {
    & (Join-Path $ProjectRoot "setup.ps1") -IdfPath $IdfPath -SkipTarget
}

if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) {
    throw "idf.py is not available. Install ESP-IDF v5.2/v5.3 or pass -IdfPath."
}

if (-not $SkipWebPack) {
    $packer = Join-Path $ProjectRoot "web\pack_assets.py"
    if (Test-Path $packer) {
        Write-Host "Generating embedded web assets..." -ForegroundColor Cyan
        python $packer
    }
}

Push-Location $ProjectRoot
try {
    if ($Clean) {
        idf.py fullclean
    }
    if (-not (Test-Path (Join-Path $ProjectRoot "sdkconfig"))) {
        idf.py set-target esp32s3
    }
    idf.py build
    if ($SizeReport) {
        idf.py size
        idf.py size-components
    }
    Write-Host "Build completed successfully." -ForegroundColor Green
} finally {
    Pop-Location
}
