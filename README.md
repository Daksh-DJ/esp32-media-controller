# ESP32 Now Playing Media Display

A Wi-Fi-connected OLED display built on an **ESP32** that renders live album art, track information, and a playback-state equalizer animation for YouTube Music played on a **Bose Smart Soundbar 600**, driven by a local Python bridge.

## Project Structure

```text
esp32-media-controller/
├── bridge/
│   ├── server.py           # Local Flask/pybose bridge serving binary frames
│   └── requirements.txt    # Python dependencies
├── firmware/
│   └── esp32_media_controller/
│       └── esp32_media_controller.ino
├── .gitignore
└── README.md
```

## Architecture

Instead of parsing JSON on the microcontroller, the Python bridge pre-renders each track view into a compact **1,025-byte raw binary payload** and serves it over HTTP:

- **Bytes `0–1023`:** 1-bit monochrome `128×64` bitmap (`128 × 64 / 8 = 1,024` bytes)
- **Byte `1024`:** Playback state flag (`1` = playing, `0` = paused)

On the ESP32 side, work is split across both cores using FreeRTOS:

- **Core 0 (`fetchTask`):** Polls the Python server every `2 s` (`8,192`-byte stack, `3 s` HTTP timeout, `2 s` stream read timeout) and writes validated `1,025`-byte frames into `sharedFrame`.
- **Synchronization:** A FreeRTOS mutex (`frameMutex`) protects `sharedFrame` and `hasNewFrame` so Core 1 never draws a half-updated frame.
- **Core 1 (`loop`):** Copies updated frames into `localFrame` on change and updates a `72×22 px` equalizer region every `30 ms` (~33 FPS target) over Fast-Mode I2C (`400 kHz`). When paused, the bars collapse to a horizontal line.

```text
Bose Smart Soundbar 600 ──► Python Bridge (pybose, Flask, Pillow)
                                      │
                          HTTP (1,025 B binary payload)
                                      ▼
                            ESP32 Core 0 (fetchTask)
                                      │
                          Mutex-protected double buffer
                                      ▼
                            ESP32 Core 1 (loop) ──► SSD1306 OLED (I2C, 400 kHz)
```

## Hardware & Wiring

| Component | ESP32 Pin | Notes |
|---|---|---|
| SSD1306 VCC | `3V3` | 0.96" 128×64 yellow-blue I2C OLED (16 px yellow top, 48 px blue bottom) |
| SSD1306 GND | `GND` | Common ground |
| SSD1306 SDA | `GPIO 21` | Hardware I2C SDA |
| SSD1306 SCL | `GPIO 22` | Hardware I2C SCL (`0x3C`, `400 kHz`) |

## Prerequisites

- **Firmware:** Arduino IDE with the **ESP32 board package**, plus `Adafruit GFX Library` and `Adafruit SSD1306` (`WiFi`, `HTTPClient`, `Wire`, and FreeRTOS are included with the ESP32 core).
- **Bridge:** Python 3 with `pybose`, `Flask`, `Pillow`, and `requests`.

## Setup & Usage

### 1. Run the Python bridge
```bash
pip install -r bridge/requirements.txt
python bridge/server.py
```
Configure your local Bose connection settings or credentials inside `bridge/server.py` (or via environment variables if your script uses them) before starting the server.

### 2. Flash the ESP32 firmware
1. Open `firmware/esp32_media_controller/esp32_media_controller.ino` in Arduino IDE.
2. Replace the placeholder values with your local network details and the exact HTTP endpoint printed or exposed by `bridge/server.py`:
   ```cpp
   const char* ssid = "WIFI_SSID";
   const char* password = "WIFI_PASSWORD";
   const char* serverUrl = "PYTHON_SERVER_URL";
   ```
3. Select your ESP32 board and COM port, then upload. On boot, the OLED displays Wi-Fi status and the ESP32's local IP address before switching to the live display.

## Known Trade-offs & Notes

- **Synthetic equalizer:** The 18 animated bars use a `sinf`/`cosf` waveform gated by byte `1024` (play/pause state) rather than live audio FFT.
- **Fixed-length HTTP response:** `fetchTask` checks `http.getSize() == 1025`, so the server needs to send a fixed `Content-Length: 1025` header rather than chunked transfer encoding.
- **I2C frame budget:** Transferring all `1,024` bytes over `400 kHz` I2C takes roughly `23–28 ms` including protocol overhead, leaving limited headroom inside the `30 ms` animation interval.