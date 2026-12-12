$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = if ($env:PLATFORMIO_BUILD_DIR) { $env:PLATFORMIO_BUILD_DIR } else { "$root\.pio\build" }
$bin = "$build\t-embed-cc1101"
$packages = "$HOME\.platformio\packages"
$esptool = "$packages\tool-esptoolpy\esptool.py"
$bootApp = "$packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin"
$out = "$root\firmware\Ember-T-Embed-CC1101"
New-Item -ItemType Directory -Force "$root\firmware" | Out-Null
python $esptool --chip esp32s3 merge_bin -o "$out-USB.bin" --flash_size 16MB --flash_freq 80m --flash_mode dio `
    0x0 "$bin\bootloader.bin" 0x8000 "$bin\partitions.bin" 0xe000 $bootApp 0x10000 "$bin\firmware.bin"
if ($LASTEXITCODE) { throw 'Merge failed' }
Copy-Item "$bin\firmware.bin" "$out-Launcher.bin"
python $esptool --chip esp32s3 image_info "$out-Launcher.bin"
if ($LASTEXITCODE) { throw 'Invalid app image' }
