param(
    [ValidatePattern('^[A-Za-z0-9_-]{1,64}$')][string]$Device = 'dev_001',
    [ValidateRange(1,168)][int]$LookbackHours = 24,
    [ValidateRange(10,300)][int]$RefreshSeconds = 30,
    [switch]$Once,
    [switch]$Silent,
    [switch]$TestSound
)

$ErrorActionPreference = 'Stop'
$grafanaUrl = 'http://20.2.80.237:3000'
function Play-StatusSound([string]$State) {
    try {
        switch ($State) {
            'Aktif' {
                [Console]::Beep(650, 130)
                [Console]::Beep(1050, 220)
            }
            'Data berhenti' {
                [Console]::Beep(650, 180)
                [Console]::Beep(350, 330)
            }
            'Server tidak dapat dicek' {
                [Console]::Beep(380, 150)
                Start-Sleep -Milliseconds 100
                [Console]::Beep(380, 150)
                Start-Sleep -Milliseconds 100
                [Console]::Beep(380, 150)
            }
        }
    } catch {
        Write-Warning "Bunyi alarm tidak dapat diputar. Periksa perangkat audio Windows."
    }
}

if ($TestSound) {
    foreach ($state in 'Aktif', 'Data berhenti', 'Server tidak dapat dicek') {
        Write-Host "Tes bunyi: $state"
        Play-StatusSound $state
        Start-Sleep -Milliseconds 500
    }
    return
}

function New-QueryBody {
    $dashboard = Invoke-RestMethod -Uri "$grafanaUrl/api/dashboards/uid/adt24kk" -TimeoutSec 12
    $source = $dashboard.dashboard.panels | Where-Object { $_.id -eq 1 } | Select-Object -First 1
    if (!$source.datasource.uid) { throw 'Sumber data panel Leq tidak ditemukan di dashboard Grafana.' }

    $flux = @"
from(bucket: "PengukuranKebisingan")
  |> range(start: -${LookbackHours}h)
  |> filter(fn: (r) => r._measurement == "Leq" and r.no_dev == "$Device")
  |> last()
"@
    @{
        from = "now-${LookbackHours}h"
        to = 'now'
        queries = @(@{
            refId = 'A'
            datasource = @{ uid = $source.datasource.uid; type = $source.datasource.type }
            query = $flux
            intervalMs = 60000
            maxDataPoints = 100
        })
    } | ConvertTo-Json -Depth 6 -Compress
}

$body = $null
$previousState = $null
$lastChange = $null
$lastRows = @()

if (!$Once) {
    try { $Host.UI.RawUI.WindowTitle = "SUARA Pantau Data - $Device" } catch {}
}

do {
    $checkError = $null
    try {
        if (!$body) { $body = New-QueryBody }
        $response = Invoke-RestMethod -Uri "$grafanaUrl/api/ds/query" -Method Post -Body $body -ContentType 'application/json' -TimeoutSec 15
        if ($response.results.A.error) { throw $response.results.A.error }
        $rows = @(foreach ($frame in $response.results.A.frames) {
            $fields = $frame.schema.fields
            $columns = $frame.data.values
            $timeIndex = -1
            for ($i = 0; $i -lt $fields.Count; $i++) {
                if ($fields[$i].type -eq 'time') { $timeIndex = $i; break }
            }
            if ($timeIndex -lt 0 -or !$columns[$timeIndex].Count) { continue }

            for ($i = 0; $i -lt $fields.Count; $i++) {
                if ($i -eq $timeIndex -or !$columns[$i].Count) { continue }
                $timestamp = [DateTimeOffset]::FromUnixTimeMilliseconds([long]$columns[$timeIndex][-1])
                [pscustomobject]@{
                    Parameter = if ($fields[$i].labels._field) { $fields[$i].labels._field } else { $fields[$i].name }
                    Nilai = $columns[$i][-1]
                    Timestamp = $timestamp
                }
            }
        })
        $state = 'Data berhenti'
        $color = 'Yellow'
        if ($rows.Count) {
            $lastRows = $rows
            $latest = ($rows | Sort-Object Timestamp -Descending | Select-Object -First 1).Timestamp
            if (([DateTimeOffset]::UtcNow - $latest).TotalSeconds -le 150) {
                $state = 'Aktif'
                $color = 'Green'
            }
        }
    } catch {
        $body = $null
        if ($Once) { throw }
        $state = 'Server tidak dapat dicek'
        $color = 'Red'
        $checkError = $_.Exception.Message
    }
    if ($state -ne $previousState) {
        $lastChange = Get-Date
        if ($previousState -and !$Once -and !$Silent) { Play-StatusSound $state }
        $previousState = $state
    }
    if (!$Once) { Clear-Host }
    Write-Host "SUARA | Data diterima InfluxDB | $Device" -ForegroundColor Cyan
    Write-Host ('Waktu pengecekan: ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss zzz'))
    Write-Host ('Status: {0} | Sejak {1:HH:mm:ss}' -f $state, $lastChange) -ForegroundColor $color
    if ($checkError) { Write-Host "Pengecekan gagal: $checkError" -ForegroundColor Red }
    if ($state -eq 'Data berhenti') {
        Write-Host 'Belum ada titik dalam 150 detik terakhir.' -ForegroundColor Yellow
    }
    if ($lastRows.Count) {
        $latest = ($lastRows | Sort-Object Timestamp -Descending | Select-Object -First 1).Timestamp
        $age = [DateTimeOffset]::UtcNow - $latest
        Write-Host ('Data terakhir: {0:yyyy-MM-dd HH:mm:ss zzz} | Umur: {1:n0} detik' -f $latest.ToLocalTime(), $age.TotalSeconds)
        $lastRows | Sort-Object Parameter | Format-Table Parameter, Nilai, @{
            Label = 'Waktu pengukuran'
            Expression = { $_.Timestamp.ToLocalTime().ToString('HH:mm:ss zzz') }
        } -AutoSize | Out-Host
    } elseif (!$checkError) {
        Write-Host "Tidak ada data untuk $Device dalam $LookbackHours jam terakhir." -ForegroundColor Yellow
    }
    if (!$Once) {
        Write-Host "Refresh setiap $RefreshSeconds detik. Tekan Ctrl+C untuk berhenti."
        Start-Sleep -Seconds $RefreshSeconds
    }
} until ($Once)
