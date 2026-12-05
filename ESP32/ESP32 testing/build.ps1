param([string]$OutputDir)
$ErrorActionPreference='Stop'
$cli=(Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (!$cli) {
  $cli=@("$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe","$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe") | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
}
if (!$cli){throw 'Arduino CLI tidak ditemukan. Buka Sonometri_Testing.ino di Arduino IDE.'}
$fqbn='esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240'
if (!$OutputDir){$OutputDir=Join-Path $env:LOCALAPPDATA 'Temp\Sonometri_Testing_build'}
& $cli compile --fqbn $fqbn --output-dir $OutputDir (Join-Path $PSScriptRoot 'Sonometri_Testing')
if ($LASTEXITCODE -ne 0){throw "Compile gagal: $LASTEXITCODE"}
