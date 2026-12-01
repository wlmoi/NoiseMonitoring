[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_][A-Za-z0-9_-]*@[A-Za-z0-9][A-Za-z0-9.-]*$')][string]$Target,
    [ValidateRange(0, 32)][int]$Camera = 0,
    [ValidateRange(1024, 65535)][int]$LocalPort = 8766,
    [ValidateRange(1024, 65535)][int]$RemotePort = 8766,
    [ValidateRange(160, 1920)][int]$Width = 640,
    [ValidateRange(120, 1080)][int]$Height = 480,
    [ValidateRange(1, 60)][int]$Fps = 30
)
$ErrorActionPreference = 'Stop'
Get-Command ssh, scp -ErrorAction Stop | Out-Null
$remoteFolder = '.local/share/b200-traffic-live'
& ssh -o ConnectTimeout=5 $Target "python3 -c 'import cv2' && mkdir -p $remoteFolder"
if ($LASTEXITCODE) { throw 'SSH atau OpenCV belum siap. Periksa jaringan, akun Pi, dan instalasi python3-opencv.' }
& scp -o ConnectTimeout=5 (Join-Path $PSScriptRoot 'camera_agent.py') "${Target}:$remoteFolder/"
if ($LASTEXITCODE) { throw 'Gagal menyalin program kamera ke Pi.' }
Write-Host "Biarkan jendela ini aktif. Buka terminal lain dan jalankan .\Start-Live.ps1 -PiPort $LocalPort"
& ssh -t -o ExitOnForwardFailure=yes -o ServerAliveInterval=10 -L "127.0.0.1:${LocalPort}:127.0.0.1:${RemotePort}" $Target "python3 $remoteFolder/camera_agent.py --port $RemotePort --camera $Camera --width $Width --height $Height --fps $Fps"
if ($LASTEXITCODE) { throw "Koneksi Pi berakhir dengan kode $LASTEXITCODE." }
