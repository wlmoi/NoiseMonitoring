# SONOMETRI V1 — Separate Build Script (NO Upload / NO Flash)
# Compiles both compile-time profiles into isolated build directories inside SONOMETRI/build/:
#   1. Variant A (no_sd)   : SONOMETRI_ENABLE_SDMMC=0 (Baseline V7 SCK=GPIO40)
#   2. Variant B (with_sd) : SONOMETRI_ENABLE_SDMMC=1 (PROVISIONAL SCK=GPIO42, SDMMC=39/38/40)

$ErrorActionPreference = "Stop"

$ArduinoCli = "D:\NoiseMonitoring\arduino-ide_2.3.11_Windows_64bit\resources\app\lib\backend\resources\arduino-cli.exe"
$Fqbn       = "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240"
$SketchDir  = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\firmware\SONOMETRI_V1"
$BuildNoSd  = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\build\no_sd"
$BuildSd    = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\build\with_sd"
$EvidDir    = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\evidence"

New-Item -ItemType Directory -Force -Path $BuildNoSd | Out-Null
New-Item -ItemType Directory -Force -Path $BuildSd   | Out-Null
New-Item -ItemType Directory -Force -Path $EvidDir   | Out-Null

Write-Host "=== Compiling SONOMETRI_V1 Variant A (SONOMETRI_ENABLE_SDMMC=0, SCK=GPIO40) ==="
& $ArduinoCli compile --fqbn $Fqbn --build-path $BuildNoSd --build-property "compiler.cpp.extra_flags=-DSONOMETRI_ENABLE_SDMMC=0" $SketchDir 2>&1 | Tee-Object -FilePath "$EvidDir\firmware_compile_no_sd.txt"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== Compiling SONOMETRI_V1 Variant B (SONOMETRI_ENABLE_SDMMC=1, SCK=GPIO42 PROVISIONAL) ==="
& $ArduinoCli compile --fqbn $Fqbn --build-path $BuildSd --build-property "compiler.cpp.extra_flags=-DSONOMETRI_ENABLE_SDMMC=1" $SketchDir 2>&1 | Tee-Object -FilePath "$EvidDir\firmware_compile_with_sd.txt"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== BOTH SONOMETRI_V1 VARIANTS COMPILED SUCCESSFULLY (NO FLASH PERFORMED) ==="
