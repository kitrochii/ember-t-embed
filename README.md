<p align="center"><img src="docs/flame.png" width="72" alt="Ember"></p>
<h1 align="center">Ember</h1>
<p align="center">Pixel firmware for the LILYGO T-Embed CC1101 · ESP32-S3 · 16 MB flash</p>
<p align="center">
  <a href="https://kitrochii.github.io/ember-t-embed/"><b>Flash via USB</b></a> ·
  <a href="https://github.com/kitrochii/ember-t-embed/releases/latest/download/Ember-T-Embed-CC1101-Launcher.bin">Download for Launcher</a> ·
  <a href="https://github.com/kitrochii/ember-t-embed/releases">Releases</a>
</p>

| Home | Apps |
|:---:|:---:|
| ![Animated flame](docs/home.gif) | ![Scrolling menu](docs/menu.gif) |
| **LED ring** | **Stopwatch** |
| ![LED colors](docs/ring.gif) | ![Stopwatch](docs/timer.gif) |

These 320 × 170 previews were rendered from the UI code using a simulated display.

## Install

Use the **T-Embed CC1101 with 16 MB flash**. The original T-Embed has a different pinout.

- **Browser:** Connect a USB data cable, open the [flasher](https://kitrochii.github.io/ember-t-embed/) in desktop Chrome or Edge, click **Flash via USB**, select the ESP32-S3 port and confirm installation.
- **Launcher:** Copy the [app image](firmware/Ember-T-Embed-CC1101-Launcher.bin) to microSD, then select **Launcher → SD → file → Install**.
- **Manual USB:** Write the [full image](firmware/Ember-T-Embed-CC1101-USB.bin) at `0x0`. Both USB methods replace the bootloader, partition table and saved settings. Back up anything you need first.

If the port is missing, close any serial monitor. Hold the dial (BOOT) while plugging in USB, then release it and select the port again.

## Controls

Turn the dial to navigate, press to select, and tap **Back** to return. The status bar shows battery charge and the current Wi-Fi and BLE states. Both radios turn off after a scan; results stay on screen.

**Deep sleep:** Hold Back for 1.5 seconds, then release it when prompted. Press Back again to wake. Version 0.3.3 switches to the board's EXT1 wake source on GPIO 6 and checks it before blanking the screen. The build has been verified; wake-up on physical hardware is still unconfirmed.

## Apps

| App | Features |
|---|---|
| Sub-GHz | Live RSSI and peak on 315, 433.92, 868.35 and 915 MHz. Turn to tune, press to clear. |
| Infrared | Receive NEC frames, check the inverted command byte and display the address, command and frame count. |
| NFC | Press the dial near an ISO 14443-A tag to show ATQA, SAK and UID length. |
| Wi-Fi / BLE | Passive 2.4 GHz network and BLE advertisement scans, up to 32 entries each. |
| Files | Browse FAT32 microSD, up to 128 entries per directory. View non-script files in 64-byte ASCII or hex pages. QR mode supports 1–64 bytes without embedded NULs. |
| JavaScript | Run `.js` files from microSD and scroll through console output. |
| Sound meter | Live microphone peak in dBFS. Press to reset the peak. No audio is stored. |
| LED ring | Turn to change color, press to switch off, tap Back to keep the current color until sleep. |
| Stopwatch | Press to start or pause. Turn while paused to reset. Timing continues outside the app. |
| I2C scanner | List responding addresses from `0x08` to `0x77`. Labels reflect the stock board layout. |
| Diagnostics | PN532 acknowledgment, IR edge count, battery voltage and free heap. |
| Settings | Preview and save brightness or reverse the dial direction. |

## Scripts

Save a `.js` file in `/interpreter` on microSD. Open **JavaScript**, select the file and press the dial to run it. Press again to rerun or tap Back to stop.

```js
print("Ember");
console.log("2 + 2 =", 2 + 2);
delay(500);
print("Done");
```

Micro QuickJS 0.0.6 limits: 16 KiB source, 64 KiB interpreter memory and 8 seconds per run. `Math` and `JSON` are available. Ember does not implement Bruce's module API, WebUI or remote protocol.

## Build

```sh
python -m pip install platformio
python -m platformio run
python -m platformio run -t upload
```

Use `--upload-port COMx` to select a specific port. On Windows, if the linker cannot write `firmware.map`, choose an ASCII-only build path. The packaging script uses the default PlatformIO packages directory.

```powershell
$env:PLATFORMIO_BUILD_DIR = "$env:LOCALAPPDATA\Temp\ember-build"
python -m platformio run
.\tools\package.ps1
```

The generated QuickJS headers are included. To regenerate them, install a host C compiler and run `python tools/generate_js_headers.py <path-to-mquickjs-0.0.6>`.

GitHub Pages serves the root of `main`. The [flasher](index.html) uses [ESP Web Tools](https://github.com/esphome/esp-web-tools) and the [USB manifest](firmware/manifest.json). For local testing, run `python -m http.server 8000 --bind 127.0.0.1` and open `http://127.0.0.1:8000/`.

## Credits

Based on Amber 0.2.1, with board and encoder support adapted from [Bruce 1.17](https://github.com/BruceDevices/firmware/tree/2b6ba4d490bfcf94ce2574c6154537dbd5838c3d). Board pinout, microphone configuration and wake source follow [LILYGO's T-Embed CC1101 reference](https://github.com/Xinyuan-LilyGO/T-Embed-CC1101).

[AGPL-3.0](LICENSE) · [Micro QuickJS license](include/MQUICKJS-LICENSE)
