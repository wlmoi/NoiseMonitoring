[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Terminal', 'Dashboard', 'Firmware')][string]$Mode,
    [string]$Port = 'COM10'
)

$ErrorActionPreference = 'Stop'

if ($Mode -eq 'Dashboard') {
    $candidates = @()
    $lastIpPath = Join-Path $PSScriptRoot '.last_esp32_ip.txt'
    if (Test-Path -LiteralPath $lastIpPath) {
        $lastIp = (Get-Content -LiteralPath $lastIpPath -Raw).Trim()
        if ($lastIp -match '^\d{1,3}(\.\d{1,3}){3}$') { $candidates += $lastIp }
    }
    $candidates += @('192.168.137.97', 'suara.local', '192.168.4.1')
    if ([IO.Ports.SerialPort]::GetPortNames() -contains $Port) {
        $query = [IO.Ports.SerialPort]::new($Port, 115200)
        $query.DtrEnable = $true
        $query.WriteTimeout = 500
        try {
            $query.Open()
            $null = $query.ReadExisting()
            $query.Write("wifi status`r`n")
            Start-Sleep -Milliseconds 1100
            $match = [regex]::Match($query.ReadExisting(), '"sta_ip":"([\d.]+)"')
            if ($match.Success -and $match.Groups[1].Value -ne '0.0.0.0') {
                $candidates = @($match.Groups[1].Value) + $candidates
            }
        } catch [System.Management.Automation.MethodInvocationException] {
            Write-Host 'Port serial sedang dipakai. Memeriksa alamat Wi-Fi yang tercatat.'
        } finally { $query.Dispose() }
    }
    foreach ($candidate in ($candidates | Select-Object -Unique)) {
        try {
            $metrics = Invoke-RestMethod -Uri "http://$candidate/api/metrics" -TimeoutSec 2
            if ($null -ne $metrics.audio_hw) {
                Start-Process "http://$candidate/?view=clean"
                return
            }
        } catch [System.Net.WebException] { continue }
    }
    throw 'Dashboard SUARA belum terjangkau. Gunakan firmware SUARA, lalu sambungkan PC ke Wi-Fi perangkat atau SUARA-ESP32S3-AP.'
}

if ($Mode -eq 'Firmware') {
    Push-Location $PSScriptRoot
    try {
        $env:IDF_PATH = 'C:\Espressif\frameworks\esp-idf-v5.3.2'
        $env:IDF_TOOLS_PATH = 'C:\Espressif\tools'
        Write-Host 'Tutup Serial Monitor Arduino IDE dan terminal SUARA. App-flash me-restart alat.'
        python web/pack_assets.py
        if ($LASTEXITCODE -ne 0) { throw 'Gagal menyiapkan aset web' }
        & (Join-Path $env:IDF_PATH 'export.ps1') | Out-Null
        idf.py build
        if ($LASTEXITCODE -ne 0) { throw 'Build gagal' }
        if ((Read-Host 'Ketik FLASH untuk memasang aplikasi SUARA ke perangkat ini') -ne 'FLASH') { return }
        idf.py -p $Port -b 460800 app-flash
        if ($LASTEXITCODE -ne 0) { throw 'App-flash gagal' }
    } finally { Pop-Location }
    return
}

$logDir = Join-Path $env:LOCALAPPDATA 'SUARA\logs'
$null = New-Item -ItemType Directory -Path $logDir -Force
$logPath = Join-Path $logDir ('serial-{0:yyyyMMdd-HHmmss-fff}.log' -f (Get-Date))
$serial = [IO.Ports.SerialPort]::new($Port, 115200)
$serial.DtrEnable = $true
$serial.WriteTimeout = 1000
$serial.NewLine = "`r`n"
$writer = $null
try {
    $serial.Open()
    $writer = [IO.StreamWriter]::new($logPath, $false)
    $writer.AutoFlush = $true
    Write-Host "SUARA USB $Port | 115200 baud | $logPath"
    Write-Host 'Ketik gps status, storage status, storage csv atau wifi status lalu Enter. Esc menutup port.'
    $line = ''
    while ($true) {
        $data = $serial.ReadExisting()
        if ($data) {
            [Console]::Write($data)
            $writer.Write($data)
        }
        if ([Console]::KeyAvailable) {
            $key = [Console]::ReadKey($true)
            if ($key.Key -eq 'Escape') { break }
            if ($key.Key -eq 'Enter') {
                if ($line.Length) { $serial.WriteLine($line); $line = '' }
                [Console]::WriteLine()
            } elseif ($key.Key -eq 'Backspace' -and $line.Length) {
                $line = $line.Substring(0, $line.Length - 1)
                [Console]::Write("`b `b")
            } elseif ($line.Length -lt 250 -and -not [char]::IsControl($key.KeyChar)) {
                $line += $key.KeyChar
                [Console]::Write($key.KeyChar)
            }
        }
        Start-Sleep -Milliseconds 50
    }
} catch [System.Management.Automation.MethodInvocationException] {
    throw "Tidak dapat menggunakan $Port. Tutup Arduino Serial Monitor atau program serial lain. $($_.Exception.InnerException.Message)"
} finally {
    if ($writer) { $writer.Dispose() }
    $serial.Dispose()
}
