<#
.SYNOPSIS
    SUARA ESP32-S3 Environment Setup Script (Windows PowerShell)
.DESCRIPTION
    Locates ESP-IDF v5.2+/v5.3+ installation, activates export.ps1, verifies Python/g++ host tools,
    packs embedded web UI assets, and sets the ESP-IDF target to esp32s3.
#>
[CmdletBinding()]
param(
    [string]$IdfPath = "",
    [switch]$SkipTarget
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

function Find-EspIdf {
    param([string]$ExplicitPath)
    $candidates = @()
    if ($ExplicitPath) { $candidates += $ExplicitPath }
    if ($env:IDF_PATH) { $candidates += $env:IDF_PATH }
    $searchRoots = @(
        "C:\Espressif\frameworks",
        "D:\Espressif\frameworks",
        "$env:USERPROFILE\esp",
        "C:\esp"
    )
    foreach ($root in $searchRoots) {
        if (Test-Path $root) {
            Get-ChildItem -Path $root -Directory -Filter "esp-idf*" -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                ForEach-Object { $candidates += $_.FullName }
        }
    }
    foreach ($cand in $candidates) {
        if ($cand -and (Test-Path (Join-Path $cand "export.ps1"))) {
            return $cand
        }
    }
    return $null
}

Write-Host "=== SUARA ESP32-S3 Setup ===" -ForegroundColor Cyan
Write-Host "Project directory: $ProjectRoot"

$resolvedIdf = Find-EspIdf -ExplicitPath $IdfPath
if ($resolvedIdf) {
    Write-Host "Found ESP-IDF at: $resolvedIdf" -ForegroundColor Green
    $env:IDF_PATH = $resolvedIdf
    if (-not $env:IDF_TOOLS_PATH -and (Test-Path "C:\Espressif\tools")) {
        $env:IDF_TOOLS_PATH = "C:\Espressif\tools"
    }
    & (Join-Path $resolvedIdf "export.ps1")
    idf.py --version
    if (-not $SkipTarget) {
        Push-Location $ProjectRoot
        try {
            idf.py set-target esp32s3
        } finally {
            Pop-Location
        }
    }
} else {
    Write-Warning "ESP-IDF (v5.2/v5.3) not found in IDF_PATH or standard locations (C:\Espressif\frameworks\esp-idf*)."
    Write-Host "Install ESP-IDF Windows Installer from https://dl.espressif.com/dl/esp-idf/ and rerun .\setup.ps1 -IdfPath <path>" -ForegroundColor Yellow
}

$py = Get-Command python -ErrorAction SilentlyContinue
if ($py) {
    Write-Host "Python: $(python --version)" -ForegroundColor Green
    $packer = Join-Path $ProjectRoot "web\pack_assets.py"
    if (Test-Path $packer) {
        Write-Host "Packing embedded web assets..."
        python $packer
    }
} else {
    Write-Warning "Python 3 not found on PATH."
}

$gpp = Get-Command g++ -ErrorAction SilentlyContinue
if ($gpp) {
    Write-Host "Host C++ compiler: $($gpp.Source)" -ForegroundColor Green
} else {
    Write-Warning "MinGW g++ not found on PATH (needed only for host unit tests)."
}
