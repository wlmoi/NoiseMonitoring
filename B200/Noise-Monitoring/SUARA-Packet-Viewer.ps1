param([string]$PiHost='noise.local',[switch]$CheckLayout)
Add-Type -AssemblyName System.Windows.Forms,System.Drawing,System.Windows.Forms.DataVisualization
[Windows.Forms.Application]::EnableVisualStyles()
$ErrorActionPreference = 'Stop'
$view = New-Object Windows.Forms.Form
$view.Text = 'SUARA | Kalibrasi dan paket'
$view.ClientSize = [Drawing.Size]::new(1050,740)
$view.MinimumSize = [Drawing.Size]::new(900,660)
$view.StartPosition = 'CenterScreen'
$view.BackColor = '#101926'
$view.ForeColor = '#ECF5FF'
$view.Font = [Drawing.Font]::new('Segoe UI',10)

function Add-ViewerButton($label,$x,$w,$action) {
    $b = New-Object Windows.Forms.Button
    $b.SetBounds($x,113,$w,36)
    $b.Text = $label
    $b.FlatStyle = 'Flat'
    $b.BackColor = '#233B50'
    $b.ForeColor = '#ECF5FF'
    $b.Add_Click($action)
    $view.Controls.Add($b)
}
$title = New-Object Windows.Forms.Label
$title.SetBounds(20,14,950,32)
$title.Text = 'SUARA  /  Kalibrasi dan paket'
$title.Font = [Drawing.Font]::new('Segoe UI',19)
$title.ForeColor = '#72E6CD'
$view.Controls.Add($title)
$inputBox = New-Object Windows.Forms.TextBox
$inputBox.SetBounds(20,52,1010,52)
$inputBox.Anchor = 'Top,Left,Right'
$inputBox.Multiline = $true
$inputBox.ScrollBars = 'Vertical'
$inputBox.BackColor = '#203448'
$inputBox.ForeColor = '#ECF5FF'
$view.Controls.Add($inputBox)
$status = New-Object Windows.Forms.Label
$status.SetBounds(20,156,1010,44)
$status.Anchor = 'Top,Left,Right'
$status.Text = 'Tempel output JSON MQTT dan/atau baris [DIAG] di atas, lalu klik Baca. Bisa juga buka satu frame USB .bin.'
$view.Controls.Add($status)
$split = New-Object Windows.Forms.SplitContainer
$split.SetBounds(20,204,1010,516)
$split.Anchor = 'Top,Bottom,Left,Right'
$split.SplitterDistance = 405
$view.Controls.Add($split)
$grid = New-Object Windows.Forms.DataGridView
$grid.Dock = 'Fill'
$grid.ReadOnly = $true
$grid.AllowUserToAddRows = $false
$grid.RowHeadersVisible = $false
$grid.AutoSizeColumnsMode = 'Fill'
$grid.BackgroundColor = '#17263A'
$grid.DefaultCellStyle.BackColor = '#1C2E43'
$grid.DefaultCellStyle.ForeColor = '#ECF5FF'
[void]$grid.Columns.Add('key','Parameter')
[void]$grid.Columns.Add('value','Nilai')
$split.Panel1.Controls.Add($grid)
$chart = New-Object Windows.Forms.DataVisualization.Charting.Chart
$chart.Dock = 'Fill'
$chart.BackColor = '#17263A'
$area = New-Object Windows.Forms.DataVisualization.Charting.ChartArea 'data'
$area.BackColor = '#17263A'
foreach ($axis in @($area.AxisX,$area.AxisY)) {
    $axis.LabelStyle.ForeColor = '#ECF5FF'
    $axis.TitleForeColor = '#ECF5FF'
    $axis.LineColor = '#9EB3C9'
    $axis.MajorGrid.LineColor = '#30455B'
}
$chart.ChartAreas.Add($area)
$series = New-Object Windows.Forms.DataVisualization.Charting.Series 'data'
$series.Color = '#72E6CD'
$series.BorderWidth = 2
$chart.Series.Add($series)
$split.Panel2.Controls.Add($chart)

function Row($key,$value) {
    $shown = if ($null -eq $value) {'Tidak tersedia'} else {[string]$value}
    [void]$grid.Rows.Add($key,$shown)
}
function Reset-Plot($x,$y,$type) {
    $grid.Rows.Clear()
    $series.Points.Clear()
    $series.ChartType = $type
    $area.AxisX.Title = $x
    $area.AxisY.Title = $y
}
function Read-Telemetry {
    $json = @($inputBox.Lines | Where-Object {$_.TrimStart().StartsWith('{')}) | Select-Object -Last 1
    $diag = @($inputBox.Lines | Where-Object {$_ -match '\[DIAG s=\d+\]'}) | Select-Object -Last 1
    if (!$json -and !$diag) { throw 'Tempel satu baris JSON MQTT atau baris log [DIAG].' }
    $packet = if ($json) { $json | ConvertFrom-Json }
    Reset-Plot 'Frekuensi tengah (Hz)' 'Level per pita (dB)' 'Column'
    if ($diag) {
        Row 'Sumber gain' 'Log diagnostik Pi (terpisah dari paket MQTT)'
        if ($diag -match '^(.+?)\[DIAG s=(\d+)\]') { Row 'Waktu / sumber baris log' $Matches[1].Trim(); Row 'Detik proses diagnostik' $Matches[2] }
        foreach ($match in [regex]::Matches($diag,'\b([A-Za-z_]+)=([-+]?\d+(?:\.\d+)?)(dB)?')) {
            Row ('Log: ' + $match.Groups[1].Value) ($match.Groups[2].Value + $match.Groups[3].Value)
        }
    } else {
        Row 'Calibration multiplier' 'Tidak dikirim via MQTT'
    }
    if ($packet) {
        foreach ($property in $packet.PSObject.Properties) {
            Row $property.Name $property.Value
            if ($property.Name -match '^freq_0*(\d+)(?:_(\d+))?$' -and $property.Value -is [ValueType]) {
                $hz = $Matches[1]; if ($Matches[2]) { $hz += '.' + $Matches[2] }
                [void]$series.Points.AddXY($hz,[double]$property.Value)
            }
        }
    }
    $status.Text = 'Data dibaca. Nilai kalibrasi dari log bukan pembacaan langsung dari paket MQTT.'
}
function Read-UsbFrame($bytes) {
    if ($bytes.Length -ne 24032 -or [BitConverter]::ToUInt32($bytes,0) -ne 2857740885 -or [BitConverter]::ToUInt32($bytes,24028) -ne 1437226410) {
        throw 'File harus berisi tepat satu frame USB 24.032 byte dengan penanda yang benar.'
    }
    Reset-Plot 'Waktu dalam frame (ms)' 'Amplitudo digital' 'FastLine'
    Row 'Start marker' '0xAA55AA55'
    Row 'timestamp_ms (waktu sejak boot)' ([BitConverter]::ToUInt32($bytes,4))
    Row 'latitude (mentah)' ([BitConverter]::ToSingle($bytes,8))
    Row 'longitude (mentah)' ([BitConverter]::ToSingle($bytes,12))
    Row 'calibration_multiplier (mentah)' ([BitConverter]::ToSingle($bytes,16))
    Row 'battery_percentage' ([BitConverter]::ToSingle($bytes,20))
    Row 'calibration_mode (0 normal, 1 kalibrasi)' ([BitConverter]::ToSingle($bytes,24))
    Row 'samples' '6000 float32, 48 kHz'
    Row 'End marker' '0x55AA55AA'
    for ($i=0; $i -lt 6000; $i++) {
        $sample = [BitConverter]::ToSingle($bytes,28+4*$i)
        if (![double]::IsNaN($sample) -and ![double]::IsInfinity($sample)) {
            [void]$series.Points.AddXY(($i / 48.0),[double]$sample)
        }
    }
    $status.Text = 'Frame USB lokal. Grafik menunjukkan 6.000 sampel sepanjang 125 ms. Koordinat mentah belum tentu valid.'
}
Add-ViewerButton 'Salin perintah MQTT' 20 180 {
    [Windows.Forms.Clipboard]::SetText(('ssh alvi@{0} "mosquitto_sub -h localhost -t kebisingan/alat1 -C 1 -W 75"' -f $PiHost))
    $status.Text = 'Jalankan di PowerShell. Butuh mosquitto_sub di Pi. Salin baris JSON hasilnya ke atas.'
}
Add-ViewerButton 'Salin perintah gain Pi' 212 185 {
    [Windows.Forms.Clipboard]::SetText(('ssh -t alvi@{0} "sudo journalctl -u program_TA.service -n 300 --no-pager | grep ''\[DIAG'' | tail -n 1"' -f $PiHost))
    $status.Text = 'Jalankan di PowerShell, lalu tempel baris [DIAG] terbarunya. Log mengikuti service yang terpasang.'
}
Add-ViewerButton 'Baca teks' 409 130 { try { Read-Telemetry } catch { $status.Text = $_.Exception.Message } }
Add-ViewerButton 'Buka frame USB .bin' 551 186 {
    $dialog = New-Object Windows.Forms.OpenFileDialog
    $dialog.Filter = 'USB frame (*.bin)|*.bin'
    try {
        if ($dialog.ShowDialog($view) -eq 'OK') {
            if ((Get-Item -LiteralPath $dialog.FileName).Length -ne 24032) { throw 'Pilih file satu frame berukuran 24.032 byte.' }
            Read-UsbFrame ([IO.File]::ReadAllBytes($dialog.FileName))
        }
    } catch { $status.Text = $_.Exception.Message } finally { $dialog.Dispose() }
}
if ($CheckLayout) {
    $inputBox.Lines = @('{"no_dev":"test","freq_00031_5":55.5}','test [DIAG s=5] calib=1.1250 LAeq=57.2dB')
    Read-Telemetry
    if ($series.Points.Count -ne 1 -or $grid.Rows.Count -lt 5) { throw 'MQTT/log display test failed.' }
    $bytes = New-Object byte[] 24032
    [BitConverter]::GetBytes([uint32]2857740885).CopyTo($bytes,0)
    [BitConverter]::GetBytes([single]1.125).CopyTo($bytes,16)
    [BitConverter]::GetBytes([uint32]1437226410).CopyTo($bytes,24028)
    Read-UsbFrame $bytes
    if ($series.Points.Count -ne 6000 -or [double]$grid.Rows[4].Cells[1].Value -ne 1.125) { throw 'USB display test failed.' }
    $view.Dispose()
    return
}
try { [void]$view.ShowDialog() } finally { $view.Dispose() }
