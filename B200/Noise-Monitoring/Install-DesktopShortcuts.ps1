param([switch]$StartMonitor,[switch]$StartMeasurement)

$ErrorActionPreference = 'Stop'
$desktop = [Environment]::GetFolderPath('DesktopDirectory')
$powershell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
if (!(Test-Path -LiteralPath $desktop -PathType Container)) { throw 'Folder desktop tidak ditemukan.' }

$shortcuts = @(
    @{ Name = 'SUARA Pantau Data'; Script = 'SUARA-Cek-Data.ps1'; Options = '-NoExit'; WindowStyle = 1 },
    @{ Name = 'SUARA Ukur 1 Jam'; Script = 'SUARA-Cek-Data.ps1'; Options = '-NoExit'; ScriptArgs = '-MeasureHour'; WindowStyle = 1 },
    @{ Name = 'SUARA Noise Monitoring'; Script = 'Noise-Monitoring.ps1'; Options = '-STA -WindowStyle Hidden'; WindowStyle = 1 }
)
$shell = New-Object -ComObject WScript.Shell
foreach ($entry in $shortcuts) {
    $path = Join-Path $PSScriptRoot $entry.Script
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Skrip tidak ditemukan: $path" }
    $shortcutPath = Join-Path $desktop ($entry.Name + '.lnk')
    $shortcut = $shell.CreateShortcut($shortcutPath)
    $shortcut.TargetPath = $powershell
    $shortcut.Arguments = '-NoProfile -ExecutionPolicy RemoteSigned {0} -File "{1}"' -f $entry.Options, $path
    if ($entry.ScriptArgs) { $shortcut.Arguments += ' ' + $entry.ScriptArgs }
    $shortcut.WorkingDirectory = $PSScriptRoot
    $shortcut.WindowStyle = $entry.WindowStyle
    $shortcut.Description = $entry.Name
    $shortcut.Save()
    Write-Host $shortcutPath
}

if ($StartMonitor) {
    Start-Process -FilePath (Join-Path $desktop 'SUARA Pantau Data.lnk')
}
if ($StartMeasurement) {
    Start-Process -FilePath (Join-Path $desktop 'SUARA Ukur 1 Jam.lnk')
}
