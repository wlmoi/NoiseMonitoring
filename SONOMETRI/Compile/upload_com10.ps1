param(
    [string]$Port = "COM10",
    [int]$EnableSdmmc = 0
)

$ErrorActionPreference = "Stop"

$ArduinoCli = "D:\NoiseMonitoring\arduino-ide_2.3.11_Windows_64bit\resources\app\lib\backend\resources\arduino-cli.exe"
$Fqbn       = "esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CPUFreq=240"
$SketchDir  = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\Compile\SONOMETRI_V1"
$BuildDir   = "D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\build\compile_ready"

New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

Write-Host "=== [1/2] Compiling SONOMETRI_V1 (SDMMC=$EnableSdmmc) ==="
& $ArduinoCli compile --fqbn $Fqbn --build-path $BuildDir --build-property "compiler.cpp.extra_flags=-DSONOMETRI_ENABLE_SDMMC=$EnableSdmmc" $SketchDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== [2/2] Uploading SONOMETRI_V1 to $Port ==="
& $ArduinoCli upload -p $Port --fqbn $Fqbn --input-dir $BuildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== UPLOAD TO $Port SUCCEEDED ==="
