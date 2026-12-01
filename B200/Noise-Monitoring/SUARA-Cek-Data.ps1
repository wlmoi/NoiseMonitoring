param(
    [ValidatePattern('^[A-Za-z0-9_-]{1,64}$')][string]$Device = 'dev_001',
    [ValidateRange(1,168)][int]$LookbackHours = 24,
    [ValidateRange(10,300)][int]$RefreshSeconds = 30,
    [switch]$Once,
    [switch]$MeasureHour,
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

    if ($MeasureHour) {
        $range = 'now-2h'
        $flux = @"
from(bucket: "PengukuranKebisingan")
  |> range(start: -2h)
  |> filter(fn: (r) => r._measurement == "Leq" and r.no_dev == "$Device" and
       (r._field == "leq_total" or r._field == "calib_mode"))
"@
    } else {
        $range = "now-${LookbackHours}h"
        $flux = @"
from(bucket: "PengukuranKebisingan")
  |> range(start: -${LookbackHours}h)
  |> filter(fn: (r) => r._measurement == "Leq" and r.no_dev == "$Device")
  |> last()
"@
    }
    @{
        from = $range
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

function Get-StreamingTimes($Frames, [DateTimeOffset]$Since) {
    $floor = $Since.ToUnixTimeMilliseconds()
    $levels = [System.Collections.Generic.HashSet[long]]::new()
    $streaming = [System.Collections.Generic.HashSet[long]]::new()
    foreach ($frame in $Frames) {
        $fields = $frame.schema.fields
        $columns = $frame.data.values
        $timeIndex = -1
        for ($i = 0; $i -lt $fields.Count; $i++) {
            if ($fields[$i].type -eq 'time') { $timeIndex = $i; break }
        }
        if ($timeIndex -lt 0) { continue }
        for ($i = 0; $i -lt $fields.Count; $i++) {
            if ($i -eq $timeIndex) { continue }
            $name = $fields[$i].labels._field
            if (!$name) { $name = $fields[$i].name }
            if ($name -notin 'leq_total', 'calib_mode') { continue }
            for ($j = 0; $j -lt $columns[$timeIndex].Count; $j++) {
                $time = [long]$columns[$timeIndex][$j]
                $value = $columns[$i][$j]
                if ($time -lt $floor -or $null -eq $value) { continue }
                if ($name -eq 'leq_total') { [void]$levels.Add($time) }
                elseif ($value -eq 0) { [void]$streaming.Add($time) }
            }
        }
    }
    $levels.IntersectWith($streaming)
    $levels | Sort-Object | ForEach-Object { [DateTimeOffset]::FromUnixTimeMilliseconds($_) }
}

function Start-HourMeasurement {
    $opened = [DateTimeOffset]::UtcNow
    $sessionStart = $null
    $sessionEnd = $null
    $queryBody = $null
    $previous = $null
    try { $Host.UI.RawUI.WindowTitle = "SUARA Ukur 1 Jam - $Device" } catch {}
    Write-Host "Menunggu kiriman baru $Device..." -ForegroundColor Cyan
    while ($true) {
        try {
            if (!$queryBody) { $queryBody = New-QueryBody }
            $reply = Invoke-RestMethod -Uri "$grafanaUrl/api/ds/query" -Method Post -Body $queryBody -ContentType 'application/json' -TimeoutSec 15
            if ($reply.results.A.error) { throw $reply.results.A.error }
            $now = [DateTimeOffset]::UtcNow
            $samples = @(Get-StreamingTimes $reply.results.A.frames $opened | Where-Object { $_ -le $now })
            $last = if ($samples.Count) { $samples[-1] } else { $null }
            if (!$sessionStart -and $samples.Count -ge 2 -and ($now - $last).TotalSeconds -le 150) {
                $gap = ($last - $samples[-2]).TotalSeconds
                if ($gap -ge 40 -and $gap -le 90) {
                    $sessionStart = $last
                    $sessionEnd = $sessionStart.AddHours(1)
                }
            }

            Clear-Host
            Write-Host "SUARA | Ukur 1 jam | $Device" -ForegroundColor Cyan
            if ($sessionStart) {
                $minutesWithData = @($samples | Where-Object { $_ -ge $sessionStart -and $_ -lt $sessionEnd } |
                    ForEach-Object { [Math]::Min(59, [Math]::Round(($_ - $sessionStart).TotalMinutes)) } | Sort-Object -Unique).Count
                Write-Host ('Mulai {0:HH:mm:ss} | Selesai {1:HH:mm:ss} | Menit berisi data: {2}/60' -f $sessionStart.ToLocalTime(), $sessionEnd.ToLocalTime(), $minutesWithData)
                if ($now -ge $sessionEnd) {
                    $url = "$grafanaUrl/d/adt24kk/noise-monitoring?orgId=1&from=$($sessionStart.ToUnixTimeMilliseconds())&to=$($sessionEnd.ToUnixTimeMilliseconds())&timezone=browser&var-pilih_perangkat=$Device"
                    Write-Host 'Sesi selesai. Buka rentang sesi di Grafana:' -ForegroundColor Cyan
                    Write-Host $url
                    return
                }
                Write-Host ('Sisa waktu: {0:hh\:mm\:ss}' -f ($sessionEnd - $now))
            } else {
                Write-Host 'Menunggu dua kiriman Streaming baru dengan jarak 40-90 detik.'
            }
            if ($last) { Write-Host ('Kiriman Streaming terakhir sejak dibuka: {0:HH:mm:ss}' -f $last.ToLocalTime()) }
            $state = if ($last -and ($now - $last).TotalSeconds -le 150) { 'Aktif' } else { 'Data berhenti' }
        } catch {
            $queryBody = $null
            $state = 'Server tidak dapat dicek'
            Write-Host ('Pengecekan gagal. Akan dicoba lagi: ' + $_.Exception.Message) -ForegroundColor Red
        }
        if (!$Silent -and $previous -and $state -ne $previous) { Play-StatusSound $state }
        $previous = $state
        Write-Host "$state | Cek lagi dalam $RefreshSeconds detik | Ctrl+C untuk berhenti."
        Start-Sleep -Seconds $RefreshSeconds
    }
}

if ($MeasureHour) {
    if ($Once) { throw 'Pilih -MeasureHour atau -Once.' }
    Start-HourMeasurement
    return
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
