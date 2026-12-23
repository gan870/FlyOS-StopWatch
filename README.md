# Fly OS & FlyWatch Companion

Open-source firmware and Android companion app for the **M5Stack StopWatch (ESP32-S3, 466×466 round AMOLED)**.

> **Privacy first**: All phone ↔ watch data (pairing tokens, messages, replies, photos, audio streams, and status) stays **strictly device-to-device** over your local Wi-Fi LAN or direct BLE 5.0 GATT. No cloud relay, no analytics, no telemetry, and no third-party tracking SDKs.

## Features

### Watch Firmware (`OS/`) — Fly OS 2.0
- Google Material 3 Dark / Pixel Watch 3 inspired AMOLED UI with SDF anti-aliasing
- Crisp Google Noto Sans SC/TC 4bpp glyph atlas + runtime PSRAM dynamic glyph cache
- Built-in ISO/IEC 18004 QR code pairing (`lgfx_qrcode`, 4-module white quiet zone)
- Local HTTP API (`:8765`, LAN-only, mDNS `_m5sw._tcp`) + BLE 5.0 GATT companion channel
- Direct speaker PCM audio streaming (16 kHz mono, ES8311 re-init fix) & 466×466 RGB565 photo viewer
- Weather view with color-coded warning signal banners (including Hong Kong Observatory signals)
- Two-way messages with quick replies and on-screen keyboard

### Android Companion (`AndroidApp/`) — FlyWatch
- Jetpack Compose + Material 3 / Material You with floating capsule bottom navigation bar
- Offline CameraX + ZXing QR pairing (strictly restricted to private RFC1918 LAN IPv4 addresses)
- Automatic BLE 5.0 GATT fallback for time, weather, notifications, replies, and media controls
- **Hong Kong Observatory (HKO)** official Open Data integration (`rhrread`, `fnd`, `warnsum`, `warningInfo`) with color-coded typhoon/rainstorm/thunderstorm/heat/cold/fire warnings
- Open-Meteo fallback for non-Hong Kong cities (coordinates rounded to `0.1°`)
- Direct local LAN media server (`:8766`) for phone audio management, watch speaker streaming, and photo viewing/saving

## Prebuilt Releases (GitHub Releases)
Download verified binaries from the **Releases** page:
- `FlyWatch-v2.0.0-debug.apk` — Android companion app (signed with generic `CN=Android Debug` key)
- `FlyOS-StopWatch-v2.0.0-factory.bin` — Full flash image at offset `0x0` (fresh install)
- `FlyOS-StopWatch-v2.0.0-firmware.bin` — App-only update at offset `0x10000`
- `SHA256SUMS.txt` — Checksums for verification

## Build Instructions

### Watch Firmware (PlatformIO)
```powershell
cd OS
pio run -e stopwatch-3x
# Flash (replace <PORT> with your serial port)
powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1 -Yes -Port <PORT>
```

### Android Companion (Gradle / Android Studio)
- Open `AndroidApp/` in Android Studio or build with JDK 17 + Android SDK 36.
- Optional: if your project path contains non-ASCII characters, set `FLYWATCH_BUILD_DIR` to an ASCII folder path (e.g. `C:\temp\flywatch-build`).
```powershell
cd AndroidApp
gradle assembleDebug --no-daemon
```

## Security Notes
- `local.properties`, keystores (`*.jks`, `*.keystore`), compiled APKs/binaries, device backups (`_backups/`), and personal build logs are excluded via `.gitignore`.
- Never commit your own signing keys, Wi-Fi credentials, or device backups.
- Currently local LAN HTTP and unbonded BLE GATT rely on your local network/radio trust; application-layer encryption (e.g. AES-GCM) is recommended if used on untrusted public Wi-Fi.
