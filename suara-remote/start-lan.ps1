param(
    [Parameter(Mandatory = $true)]
    [string]$Esp32Url,
    [string]$BindAddress = '127.0.0.1',
    [ValidateRange(1024, 65535)]
    [int]$Port = 8080
)

$ErrorActionPreference = 'Stop'
$names = @('SUARA_LAN_URL', 'SUARA_LAN_BIND', 'PORT', 'DASHBOARD_PASSWORD', 'MQTT_URL')
$previous = @{}
foreach ($name in $names) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
Push-Location $PSScriptRoot
try {
    if (-not (Test-Path -LiteralPath 'node_modules/mqtt/package.json')) {
        & npm.cmd ci --omit=dev
        if ($LASTEXITCODE -ne 0) { throw 'Gagal memasang paket npm.' }
    }
    $secret = Read-Host 'Password dashboard untuk user viewer (minimal 16 karakter)' -AsSecureString
    if ($secret.Length -lt 16) { throw 'Password dashboard minimal 16 karakter.' }
    $env:DASHBOARD_PASSWORD = [Net.NetworkCredential]::new('', $secret).Password
    $env:SUARA_LAN_URL = $Esp32Url
    $env:SUARA_LAN_BIND = $BindAddress
    $env:PORT = [string]$Port
    [Environment]::SetEnvironmentVariable('MQTT_URL', $null, 'Process')
    Write-Host "Dashboard: http://${BindAddress}:${Port}/ (user: viewer)"
    & node.exe server.mjs
    if ($LASTEXITCODE -ne 0) { throw 'Backend SUARA berhenti dengan error.' }
} finally {
    foreach ($name in $names) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
    Pop-Location
}

