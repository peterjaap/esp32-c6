# ESP32 Spotify Remote

![ESP32 Spotify Remote](assets/esp32-spotify.jpg)

A standalone Spotify remote for the
[Waveshare ESP32-C6-Touch-AMOLED-2.16](https://docs.waveshare.com/ESP32-C6-Touch-AMOLED-2.16).
It targets the board's 480 × 480 CO5300 QSPI AMOLED, the CST9220 touch
controller, the AXP2101 power chip and the three buttons.

This branch is a port of
[seichris/esp32-spotify-remote](https://github.com/seichris/esp32-spotify-remote),
which targets the ESP32-S3-Touch-AMOLED-2.06. The `main` branch of this
repository holds a different firmware: Clawdmeter with a Spotify page that you
reach with a swipe.

## Features

- Automatic four-side rotation using the onboard QMI8658 accelerometer
- A square layout for the 480 × 480 AMOLED with a 300-pixel album cover
- Previous, play/pause, and next touch controls
- Physical buttons, front view with USB down: left (BOOT) is previous,
  middle (PWR) is play/pause, right (KEY) is next
- Current title, artists, album artwork, playback state, and progress
- Spotify Authorization Code **with PKCE**; no client secret in firmware
- Refresh-token persistence in ESP32 NVS
- Verified HTTPS using a maintained Mozilla root-certificate bundle
- Album-art download and atomic replacement in LittleFS, decoded with JPEGDEC
- Local setup page at `http://spotify-remote.local`
- A loopback OAuth helper compatible with Spotify's redirect-URI rules
- PlatformIO CI and repository checks that reject insecure TLS shortcuts
- A `hwtest` environment for board bring-up: test pattern, touch dots,
  accelerometer and button log

Spotify playback-control endpoints require an eligible Spotify account and an
active Spotify player.

## 1. Prepare the project

Install VS Code with PlatformIO, or PlatformIO Core directly. Then:

```bash
cp include/secrets.example.h include/secrets.h
```

Edit `include/secrets.h`:

```cpp
#define WIFI_SSID "your network"
#define WIFI_PASSWORD "your password"
#define SPOTIFY_CLIENT_ID "your Spotify app client ID"
```

The file is ignored by Git. Do not add a Spotify client secret; PKCE is used.

## 2. Configure Spotify

Create an app in the Spotify Developer Dashboard and add this redirect URI
**exactly**:

```text
http://127.0.0.1:4381/callback
```

Spotify allows HTTP for explicit loopback IP literals; `localhost` and an HTTP
`.local` callback are not used.

## 3. Build and flash

```bash
pio run
pio run --target upload
pio device monitor
```

LittleFS is formatted automatically on first boot, so a separate filesystem
upload is not required. The `data/` directory is kept for optional future assets.

## 4. Authorize Spotify

The ESP32 and computer must be on the same Wi-Fi.

From the repository root, run:

```bash
python3 tools/spotify_oauth_bridge.py
```

Then open:

```text
http://spotify-remote.local
```

Click **Authorize with Spotify**. Spotify returns to the loopback helper, which
forwards the short-lived callback parameters to the ESP32. Token exchange and
storage happen on the ESP32.

If `.local` resolution is unavailable, use the IP shown on the device and pass it
to the helper:

```bash
python3 tools/spotify_oauth_bridge.py --device-url http://192.168.1.123
```

## Security choices

- `setInsecure()` is intentionally absent.
- A maintained root bundle validates Spotify API and image-CDN certificates.
- A fresh secure client is configured for every request and redirect hop.
- The firmware waits for SNTP time before making TLS requests.
- OAuth uses PKCE and validates `state`.
- Tokens and authorization codes are never written to serial logs.
- The browser helper never sees the access or refresh token.

## Repository layout

```text
include/Config.h             non-secret behavior and timing
include/secrets.example.h    credential template
src/BoardPins.h              pin map of the C6 AMOLED-2.16
src/PowerManager.*           AXP2101 rails and display reset
src/BoardDisplay.*           CO5300/QSPI adapter, rotation, 2x2-aligned drawing
src/OrientationSensor.*      QMI8658 four-side orientation sensing
src/TouchController.*        CST9220 I2C touch
src/PhysicalButtons.*        BOOT, KEY and PWR buttons
src/SpotifyClient.*          PKCE, API, controls, artwork
src/OAuthPortal.*            local setup web server
src/AppUi.*                  480 × 480 UI
src/main.cpp                 application lifecycle
src/hwtest/HwTest.cpp        bring-up test (env hwtest)
partitions/                  16 MB flash layout
tools/spotify_oauth_bridge.py
.github/workflows/           CI build
```

## C6 notes

- The ESP32-C6 has no PSRAM. The cover is decoded in strips and drawn directly
  to the panel.
- The C6 ROM contains its own copy of tjpgd. It replaces the copy inside
  TJpg_Decoder and every image reads as 0 × 0, so this port uses JPEGDEC.
- The CO5300 needs drawing windows on a 2 × 2 grid. Odd windows give striped
  lines, so all drawing is widened to even coordinates.
- HTTPS keep-alive is off. With keep-alive, a response without
  Content-Length blocked the loop for minutes. A 120 s task watchdog restarts
  the board if the loop stops.
- The panel has no reset GPIO. The firmware resets it by switching the
  AXP2101 ALDO3 rail off and on.

## Status and physical-board validation

Tested on a real ESP32-C6-Touch-AMOLED-2.16: display in the upright
orientation (USB down), touch, the three buttons, Wi-Fi, Spotify
authorization, now playing, album art and playback control. The other three
orientations are not tested.

## Attribution and license

Project code is MIT licensed. See [`NOTICE.md`](NOTICE.md) for upstream and
third-party attribution.
