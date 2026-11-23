<#
  mic_live.ps1 - Live INMP441 mic status every 0.5 s (runs mic_live.py on the Pi over SSH).

  Usage (from this folder):
      powershell -ExecutionPolicy Bypass -File .\mic_live.ps1
      powershell -ExecutionPolicy Bypass -File .\mic_live.ps1 -PiHost noise.local -Minutes 10

  Colours:  GREEN = LIVE (real sound)   YELLOW = GARBAGE (random bits / bad contact)
            RED   = NO DATA (zeros)     MAGENTA = NO STREAM (ESP32 not sending)
  Ctrl+C stops it; the Pi then resumes the main service's serial reader automatically.
#>
param(
    [string]$PiHost  = "10.250.98.156",
    [string]$User    = "alvi",
    [double]$Minutes = 30
)

$remote = "cd ~/NoiseMonitoring/Software && exec ~/Documents/venv/bin/python3 -u mic_live.py --minutes $Minutes"
$sshArgs = @("-o", "BatchMode=yes", "-o", "ConnectTimeout=8", "-o", "ServerAliveInterval=5",
             "-o", "HostKeyAlias=noise.local", "$User@$PiHost", $remote)

Write-Host "Connecting to $User@$PiHost ... (Ctrl+C to stop)" -ForegroundColor Cyan
$last = ""
& ssh @sshArgs 2>&1 | ForEach-Object {
    $line = "$_"
    $color = "Gray"
    if     ($line -match "\bLIVE\b")      { $color = "Green" }
    elseif ($line -match "\bGARBAGE\b")   { $color = "Yellow" }
    elseif ($line -match "\bNO DATA\b")   { $color = "Red" }
    elseif ($line -match "\bNO STREAM\b") { $color = "Magenta" }

    $state = ""
    if ($line -match "^\S+\s+(LIVE|GARBAGE|NO DATA|NO STREAM)") { $state = $Matches[1] }
    if ($state -ne "" -and $state -ne $last -and $last -ne "") {
        [console]::Beep(1200, 120)          # audible cue on every state change
        Write-Host ("----- state changed: {0} -> {1} -----" -f $last, $state) -ForegroundColor Cyan
    }
    if ($state -ne "") { $last = $state }
    Write-Host $line -ForegroundColor $color
}
Write-Host "Disconnected." -ForegroundColor Cyan
