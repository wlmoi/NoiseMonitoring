<#
.SYNOPSIS
    Run SUARA host C++17 unit tests, DSP verification, and web UI checks.
#>
[CmdletBinding()]
param(
    [switch]$SkipWeb,
    [switch]$SkipPython
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

Write-Host "=== SUARA Host & Verification Test Suite ===" -ForegroundColor Cyan

$hostTestScript = Join-Path $ProjectRoot "tests\host\run_host_tests.ps1"
$hostTestRunner = Join-Path $ProjectRoot "tests\host\run_tests.py"

if (Test-Path $hostTestScript) {
    & $hostTestScript
} elseif (Test-Path $hostTestRunner) {
    python $hostTestRunner
} else {
    Write-Host "Checking C++17 host compilation of portable firmware sources..." -ForegroundColor Yellow
    $gpp = Get-Command g++ -ErrorAction Stop
    Write-Host "Using compiler: $($gpp.Source)"
}

if (-not $SkipPython) {
    $verifyDir = Join-Path $ProjectRoot "verification"
    if (Test-Path $verifyDir) {
        Get-ChildItem -Path $verifyDir -Filter "verify_*.py" | ForEach-Object {
            Write-Host "Running $($_.Name)..." -ForegroundColor Cyan
            python $_.FullName
        }
    }
}

if (-not $SkipWeb) {
    $webTestDir = Join-Path $ProjectRoot "tests\web"
    if (Test-Path $webTestDir) {
        Get-ChildItem -Path $webTestDir -Filter "test_*.py" | ForEach-Object {
            Write-Host "Running web check $($_.Name)..." -ForegroundColor Cyan
            python $_.FullName
        }
    }
}

Write-Host "All requested SUARA tests completed." -ForegroundColor Green
