param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$')][string]$PiHost='noise.local',
    [switch]$PrintCommand
)
$remote = @'
printf '\n=== Monitoring service ===\n'
systemctl show program_TA.service -p LoadState -p ActiveState -p SubState -p User
printf '\n=== USB serial ports ===\n'
found=no
for port in /dev/ttyACM* /dev/ttyUSB* /dev/serial/by-id/*; do
    if test -e "$port"; then ls -l "$port"; found=yes; fi
done
if test "$found" = no; then printf '%s\n' 'No USB serial ports detected.'; fi
printf '\n=== USB devices ===\n'
if command -v lsusb >/dev/null; then lsusb; else printf '%s\n' 'lsusb is not installed.'; fi
printf '\n=== Recent audio log (last 10 minutes) ===\n'
journalctl -u program_TA.service --since '10 minutes ago' -n 160 --no-pager 2>&1 | grep -Ei 'audio|ttyACM|USB read|ESP32 disconnected|Invalid audio frame|\[DIAG s=|denied|not seeing messages|no entries' | tail -n 22
'@
if ($PrintCommand) { $remote; return }
Write-Host "Reading microphone diagnostics on $PiHost. No settings will be changed."
ssh -o ConnectTimeout=8 ("alvi@" + $PiHost) ($remote -replace "`r","")
if ($LASTEXITCODE -eq 255) {
    Write-Host 'SSH did not connect. Put the laptop and Pi on the same network, then try the Pi IPv4 address.' -ForegroundColor Yellow
}
