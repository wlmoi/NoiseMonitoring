param([switch]$CheckLayout)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()

$grafana = 'http://20.2.80.237:3000/d/adt24kk/noise-monitoring?orgId=1&from=now-1h&to=now&timezone=browser&var-pilih_perangkat=dev_001&refresh=1m'
$influx = 'http://20.2.80.237:8086/orgs/d1d1485824c15d83/data-explorer?fluxScriptEditor'
$form = New-Object Windows.Forms.Form
$form.Text = 'SUARA | Noise Monitoring'
$form.ClientSize = [Drawing.Size]::new(640,618)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$form.BackColor = '#101926'
$form.ForeColor = '#ECF5FF'
$form.Font = [Drawing.Font]::new('Segoe UI',10)

function Add-Label($value,$x,$y,$w,$h,$size=10,$color='#B5C7D9') {
    $label = New-Object Windows.Forms.Label
    $label.Text = $value
    $label.SetBounds($x,$y,$w,$h)
    $label.Font = [Drawing.Font]::new('Segoe UI',$size)
    $label.ForeColor = $color
    $form.Controls.Add($label)
    return $label
}
function Add-Button($value,$x,$y,$w,$action) {
    $button = New-Object Windows.Forms.Button
    $button.Text = $value
    $button.SetBounds($x,$y,$w,42)
    $button.FlatStyle = 'Flat'
    $button.FlatAppearance.BorderColor = '#486176'
    $button.BackColor = '#233B50'
    $button.ForeColor = '#E9F8FF'
    $button.Cursor = [Windows.Forms.Cursors]::Hand
    $button.Add_Click($action)
    $form.Controls.Add($button)
    return $button
}
[void](Add-Label 'SUARA  /  CONTROL CENTER' 28 24 570 24 11 '#72E6CD')
[void](Add-Label 'Noise Monitoring' 28 49 585 54 28 '#ECF5FF')
[void](Add-Label 'Buka dashboard, jelajahi data, atau masuk ke perangkat.' 30 108 580 27)
[void](Add-Button 'Buka Grafana' 30 151 280 { Start-Process $grafana })
[void](Add-Button 'Buka InfluxDB' 330 151 280 { Start-Process $influx })
[void](Add-Label 'Alamat Raspberry Pi (nama host atau IP lokal)' 30 211 570 24)
$hostInput = New-Object Windows.Forms.TextBox
$hostInput.SetBounds(30,239,285,30)
$hostInput.Text = 'noise.local'
$hostInput.BackColor = '#203448'
$hostInput.ForeColor = '#ECF5FF'
$form.Controls.Add($hostInput)
[void](Add-Button 'SSH Raspberry Pi' 330 231 280 {
    $target = $hostInput.Text.Trim()
    if ($target -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$') { $status.Text = 'Masukkan nama host atau alamat IPv4 yang valid.'; return }
    Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile','-NoExit','-Command',"ssh alvi@$target")
})
$status = Add-Label "Belum dicek. Hubungkan laptop dan Pi ke Wi-Fi yang sama." 30 337 580 70 10 '#A9D4D9'
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 120
$check = Add-Button 'Cek koneksi TCP' 30 286 580 {
    $target = $hostInput.Text.Trim()
    if ($target -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$') { $status.Text = 'Alamat Pi tidak valid.'; return }
    $script:probes = @(
        @{Name='Grafana'; Address='20.2.80.237'; Port=3000},
        @{Name='InfluxDB'; Address='20.2.80.237'; Port=8086},
        @{Name='SSH Pi'; Address=$target; Port=22}
    )
    foreach ($probe in $script:probes) {
        $probe.Client = New-Object Net.Sockets.TcpClient
        try { $probe.Task = $probe.Client.ConnectAsync($probe.Address,$probe.Port) } catch {}
    }
    $script:deadline = [DateTime]::UtcNow.AddSeconds(3)
    $status.Text = 'Mengecek tiga layanan...'
    $check.Enabled = $false
    $timer.Start()
}
$timer.Add_Tick({
    if ([DateTime]::UtcNow -lt $script:deadline -and @($script:probes | Where-Object {$_.Task -and !$_.Task.IsCompleted}).Count) { return }
    $timer.Stop()
    $results = foreach ($probe in $script:probes) {
        $state = if ($probe.Task -and $probe.Task.Status -eq 'RanToCompletion') {'terjangkau'} else {'gagal / timeout'}
        $probe.Client.Dispose()
        "$($probe.Name): $state"
    }
    $status.Text = $results -join [Environment]::NewLine
    $check.Enabled = $true
})
[void](Add-Button 'Nilai kalibrasi dan paket' 30 405 580 {
    $pi = $hostInput.Text.Trim()
    if ($pi -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$') { $status.Text = 'Alamat Pi tidak valid.'; return }
    & (Join-Path $PSScriptRoot 'SUARA-Packet-Viewer.ps1') -PiHost $pi
})
[void](Add-Button 'Diagnostik mikrofon lewat SSH' 30 456 580 {
    $pi = $hostInput.Text.Trim()
    if ($pi -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$') { $status.Text = 'Alamat Pi tidak valid.'; return }
    $helper = Join-Path $PSScriptRoot 'SUARA-Mic-Diagnostics.ps1'
    Start-Process -FilePath 'powershell.exe' -ArgumentList @(
        '-NoProfile', '-NoExit', '-ExecutionPolicy', 'RemoteSigned', '-File', ('"' + $helper + '"'), '-PiHost', $pi
    )
})
[void](Add-Button 'Pantau data masuk InfluxDB' 30 507 580 {
    $monitor = Join-Path $PSScriptRoot 'SUARA-Cek-Data.ps1'
    Start-Process -FilePath 'powershell.exe' -ArgumentList @(
        '-NoProfile', '-NoExit', '-ExecutionPolicy', 'RemoteSigned', '-File', ('"' + $monitor + '"')
    )
})
[void](Add-Button 'Ukur 1 jam' 30 558 580 {
    $monitor = Join-Path $PSScriptRoot 'SUARA-Cek-Data.ps1'
    Start-Process -FilePath 'powershell.exe' -ArgumentList @(
        '-NoProfile', '-NoExit', '-ExecutionPolicy', 'RemoteSigned', '-File', ('"' + $monitor + '"'), '-MeasureHour'
    )
})
if ($CheckLayout) { if ($form.Controls.Count -ne 14) { throw 'Panel controls missing' }; $form.Dispose(); return }
[void]$form.ShowDialog()
