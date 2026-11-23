[CmdletBinding()]
param(
    [ValidateRange(0, 32)][int]$Camera = 0,
    [ValidateSet('auto', 'dshow', 'msmf')][string]$Backend = 'auto',
    [ValidateSet('auto', 'mjpg', 'yuy2')][string]$PixelFormat = 'auto',
    [ValidateRange(1024, 65535)][int]$Port = 8765,
    [ValidateRange(0, 65535)][int]$PiPort = 0,
    [ValidateSet(320, 416, 512, 640)][int]$ImageSize = 320,
    [ValidateRange(1, 32)][int]$Threads = 4,
    [ValidateSet('auto', 'cpu', '0')][string]$Device = 'auto',
    [switch]$Setup,
    [switch]$UseSystemPython
)
$ErrorActionPreference = 'Stop'
$venv = Join-Path $PSScriptRoot '.venv-live'
$python = Join-Path $venv 'Scripts\python.exe'
if ($UseSystemPython) {
    if ($Setup) { throw '-Setup installs into .venv-live. Omit -UseSystemPython.' }
    $python = (Get-Command python -ErrorAction Stop).Source
} elseif (!(Test-Path -LiteralPath $python)) {
    if (!$Setup) { throw 'Run .\Start-Live.ps1 -Setup to create the laptop environment.' }
    if (Get-Command py -ErrorAction SilentlyContinue) { & py -3.11 -m venv $venv }
    else { & python -m venv $venv }
    if ($LASTEXITCODE) { throw 'Failed to create virtual environment.' }
}
if ($Setup) {
    & $python -m pip install --index-url https://download.pytorch.org/whl/cpu 'torch>=2.4,<3' 'torchvision>=0.19,<1'
    if ($LASTEXITCODE) { throw 'Failed to install PyTorch.' }
    & $python -m pip install -r (Join-Path $PSScriptRoot 'requirements-live.txt')
    if ($LASTEXITCODE) { throw 'Failed to install laptop dependencies.' }
}
$options = @('--open', '--camera', $Camera, '--backend', $Backend, '--pixel-format', $PixelFormat,
    '--port', $Port, '--imgsz', $ImageSize, '--device', $Device, '--threads', $Threads)
if ($PiPort) { $options += @('--pi-port', $PiPort) }
Push-Location -LiteralPath $PSScriptRoot
try {
    & $python 'app.py' @options
    if ($LASTEXITCODE) { throw "Dashboard exited with code $LASTEXITCODE." }
} finally { Pop-Location }
