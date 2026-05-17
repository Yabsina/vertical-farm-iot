# 🌱 Smart Vertical Farm IoT System

A low-cost, open-source IoT system for real-time monitoring and automated irrigation of an indoor vertical farm.

> Final year BEng project
> London Metropolitan University, 2025/26
> Author: Yabsina

---

## What It Does

This system reads five environmental variables from an indoor vertical farm, automatically waters the plant when the soil dries out, and streams live sensor data and camera video to a browser dashboard.

- **Senses five variables every 30 seconds:** temperature, humidity, atmospheric pressure, light, soil moisture
- **Waters the plant automatically** when soil moisture drops below a configurable threshold (default 30%)
- **Streams everything to a live web dashboard** — sensor cards, trend charts, and an embedded live camera feed
- **Configurable at runtime** via a built-in captive portal at `192.168.4.1` — no need to re-flash firmware to change WiFi or thresholds
- **Total component cost:** £74.20 (compared with £130–£250 for commercial smart-garden systems)

---

## Hardware

| Component | Purpose |
|---|---|
| ESP32 DevKitC | Main controller — reads sensors, drives pump |
| ESP32-CAM (AI-Thinker) | Live MJPEG camera streaming |
| BME280 (I²C) | Temperature, humidity, atmospheric pressure |
| Capacitive soil moisture sensor v2 | Soil moisture (non-corroding) |
| LM393 light module | Ambient light detection |
| 5V opto-isolated relay | Galvanic isolation between ESP32 and pump |
| Mini submersible pump | Waters the plant |
| 9V battery | Isolated pump supply (prevents back-EMF on logic rail) |

---

## Software

- **Firmware:** Arduino C++ (also compiles with PlatformIO)
- **Messaging:** MQTT publish-subscribe via the public HiveMQ broker (`broker.hivemq.com`)
- **Dashboard:** Single-page HTML5 with Chart.js for trend charts and MQTT.js over WebSockets
- **Camera:** MJPEG streaming over HTTP, embedded directly in the dashboard via an `<img>` tag

---

## Repository Layout

```
vertical-farm-iot/
├── firmware/
│   ├── sensor_node/        ← ESP32 DevKitC firmware
│   │   ├── sensor_node.ino
│   │   └── config.example.h
│   └── camera_node/        ← ESP32-CAM firmware
│       ├── camera_node.ino
│       └── config.example.h
├── dashboard/
│   └── dashboard.html      ← Browser dashboard (open in any modern browser)
├── docs/                   ← Architecture diagrams and photos (optional)
├── README.md
├── LICENSE
└── .gitignore
```

---

## Quick Start

### 1. Configure WiFi credentials

For each firmware folder, copy `config.example.h` to a new file called `config.h` and fill in your own credentials.

On Windows / Mac / Linux:

```bash
# Sensor node
cp firmware/sensor_node/config.example.h firmware/sensor_node/config.h

# Camera node
cp firmware/camera_node/config.example.h firmware/camera_node/config.h
```

Then open each `config.h` and replace the placeholders with your real WiFi SSID and password.

> **Note:** `config.h` is excluded from git on purpose — your credentials stay on your machine. The `.example` versions only contain placeholder text.

> **Important:** The ESP32 and ESP32-CAM only support **2.4 GHz** WiFi. If your home network is 5 GHz only, use a phone hotspot for testing or set your router to mixed 2.4/5 GHz mode.

### 2. Install Arduino libraries

In Arduino IDE, open **Library Manager** and install:

- `PubSubClient` by Nick O'Leary
- `Adafruit BME280 Library`
- `Adafruit Unified Sensor` (dependency)

### 3. Flash the firmware

**Sensor node (ESP32 DevKitC):**
- Board: **ESP32 Dev Module**
- Upload speed: 921600
- Flash size: 4MB
- Open `firmware/sensor_node/sensor_node.ino`, click Upload.

**Camera node (ESP32-CAM):**
- Board: **AI Thinker ESP32-CAM**
- Partition scheme: **Huge APP (3MB No OTA / 1MB SPIFFS)**
- Open `firmware/camera_node/camera_node.ino`, click Upload.
- ⚠ The ESP32-CAM has no USB port. You'll need a USB-to-TTL adaptor or an ESP32-CAM-MB programmer.

### 4. Open the dashboard

- Open `dashboard/dashboard.html` in any modern browser (double-click).
- Open the ESP32-CAM Serial Monitor at 115200 baud, note the IP address it prints on boot.
- Edit `dashboard.html`, find the `CAMERA_IP` constant near the top of the `<script>` section, and replace it with your camera's IP.
- Refresh the dashboard. The live sensor data and camera feed should appear within a few seconds.

---

## MQTT Topics

The sensor node publishes to these topics:

| Topic | Payload | Description |
|---|---|---|
| `farm/sensor/temperature` | float | Air temperature in °C (from BME280) |
| `farm/sensor/humidity` | float | Relative humidity in % (from BME280) |
| `farm/sensor/pressure` | float | Atmospheric pressure in hPa (from BME280) |
| `farm/sensor/light` | int | Light level from LM393 |
| `farm/sensor/moisture` | int | Soil moisture in % (from capacitive sensor) |
| `farm/pump/status` | string | `"ON"` while pump runs, `"OFF"` when stopped |

Default broker: `broker.hivemq.com` (public, free, no authentication). For production use, switch to a TLS-secured broker with per-device credentials.

---

## Captive Portal Setup

To change WiFi credentials, moisture threshold, pump runtime, or sleep interval **without** re-flashing firmware:

1. Hold the **BOOT** button on the ESP32 for at least 3 seconds while powering on
2. The ESP32 starts a WiFi network called **VerticalFarm-Dashboard**
3. Connect a phone or laptop to it
4. Open a browser and go to **http://192.168.4.1**
5. Update the settings via the web form
6. Save — the ESP32 restarts and uses the new settings

This is the same pattern used by most consumer IoT devices for first-time setup.

---

## Safety Notes

- The system operates at 5V DC, well below the 50V AC SELV electric-shock threshold under BS EN 61140.
- The opto-isolated relay provides galvanic isolation between the ESP32 logic side and the pump load side.
- Keep water reservoirs separated from live electronics during testing.
- Use an RCD (Residual Current Device) on the mains socket supplying the 5V USB charger.
- The firmware includes a `forcePumpOff()` defensive pattern that runs at boot and after each cycle to guarantee the pump cannot remain on after a power glitch or watchdog reboot.

---

## Licence

Released under the MIT Licence — see [LICENSE](LICENSE) for details. You're welcome to use, modify, fork, or port this for your own setup. No warranty is provided.

---

## Acknowledgements

Thanks to my project supervisor for the weekly guidance throughout this project, and to the School of Computing and Digital Media at London Metropolitan University for the supporting module structure.

**Open-source libraries used:**
- Espressif Arduino ESP32 core
- Adafruit BME280 library
- Nick O'Leary's PubSubClient (MQTT)
- MQTT.js (browser MQTT client)
- Chart.js (charts)
- `esp32-camera` (Espressif)

**Project context:** Built as a final year project, demonstrating a complete IoT system that is open, affordable, and accessible to growers who cannot pay £130–£250 for commercial alternatives.
