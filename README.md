# 🕰️ SmartClock — Tactile Dual-Screen Study Companion

A retro-modern, distraction-free desk companion and Pomodoro timer powered by **ESP32**, featuring orientation-aware dual displays, an iPod-style tactile side scroll wheel, custom 10-bit PWM audio synthesis, and a browser-based **SmartClock OS Studio** with radar device discovery.

![Status](https://img.shields.io/badge/Status-Working%20Prototype-22c55e)
![MCU](https://img.shields.io/badge/MCU-ESP32%20DevKit-f59e0b)
![Storage](https://img.shields.io/badge/FS-LittleFS-38bdf8)

---

## ✨ Key Features

* **Tri-State Orientation UX:** Tilting the clock physically switches between **Upright (Desk Clock)**, **Left Side (Pomodoro Focus/Break)**, and **Right Side (Marketplace Apps)**, counter-rotating both screens automatically.
* **iPod-Style Tactile Controls:** Single side scroll wheel + integrated click/long-press switch (`1ms` FreeRTOS debounced quadrature reader). Hold button + spin wheel to adjust master volume (`0–100%`) with an on-screen OSD bar.
* **Direct 10-Bit Logarithmic PWM Audio:** Drives an `8Ω 2W` speaker directly via a `2N2222A` transistor (zero DFPlayer/SD card needed) for zero-lag wheel ticks, progressive tilt ticks, custom melodies (*Star Wars*, *We Are The Champions*, *Marimba*), and `8kHz` trimmed `.wav`/`.mp3` clips.
* **Ambient Auto-Brightness:** Front-mounted `11mm LDR` dynamically dims and brightens displays from dark dorm rooms to sunny study cafes.
* **Web Radar Discovery & Dual Studio (`smartclock_studio.html`):**
  * **Cyan Wi-Fi Radar:** Scans the local network for SmartClocks, renders them as live dots, and supports renaming & switching across multiple units.
  * **3×2 Drag-and-Drop Layout Dock:** Assign any Upper or Lower Pill—or **Paired Dual-Screen Suites**—to any orientation, saved persistently to `LittleFS`.
  * **Full-RGB Piskel Animator:** Draw multi-frame `18×32` (Lower) and `24×24` full-screen (Upper) animations with tools, onion skinning, and full-RGB **GIF Import/Export**.
  * **SmartScript v2 Code Pills:** Paste custom watchface & app code (including a live **Daytona Chronograph** with NTP date/day sub-dials, **Dice Roller**, and timers) directly from the browser without reflashing.

---

## 🔌 Current Breadboard Pinout (DOIT ESP32 DevKit V1)

| Component | Pin | ESP32 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **Upper 1.3" ST7789 (240×240)** | `VCC` / `GND` | `3V3` / `GND` | **3.3V only** (7-pin, `SPI_MODE3`) |
| | `SCL` / `SDA` | `GPIO 18` / `GPIO 23` | Hardware `VSPI` |
| | `RES` / `DC` / `BLK` | `GPIO 16` / `17` / `5` | `BLK` uses `5kHz` PWM |
| **Mouse Scroll Encoder** | `A` / `B` / `C` | `GPIO 32` / `33` / `GND` | External `10kΩ` pull-ups to `3V3` |
| **Tactile Push Button** | Switch | `GPIO 27` & `GND` | Short click, `1.5s` hold, Hold+Scroll Vol |
| **Speaker (`8Ω 2W`)** | Base / Collector | `GPIO 25` $\rightarrow$ `1kΩ` $\rightarrow$ `2N2222A` | `1N4148` flyback diode + series resistor |
| **Ambient Light (`11mm LDR`)** | Divider | `GPIO 34` (`ADC1`) | `3V3`–LDR–`34`–`10kΩ`–`GND` |
| **Tilt Sensor (`B10K` Temp)** | Wiper | `GPIO 35` (`ADC1`) | Being upgraded to `MPU-6050` (`21/22`) |

---

## 🗺️ Roadmap

- [x] 1.3" ST7789 Circular Display + `SPI_MODE3` Driver
- [x] `1ms` FreeRTOS Rotary Encoder + Button Hold/Volume OSD
- [x] Direct `2N2222A` 10-bit Logarithmic Audio + WAV/MP3 Trimmer
- [x] `11mm LDR` Smooth Auto-Brightness + Türkiye NTP Sync
- [x] `LittleFS` Dual-Screen Modular OS + Full-RGB Piskel + SmartScript v2
- [x] Standalone `studio.html` with Wi-Fi Radar Multi-Clock Discovery
- [ ] Replace `B10K` pot with `MPU-6050` 6-axis Gyro (`GPIO 21/22`)
- [ ] Add 2nd Lower IPS Screen (`HSPI`) + 3D Baffle Diffuser Grid
- [ ] Integrate Coin Vibration Motor + `14500` LiPo (`TP4056` + `MT3608`)
- [ ] V2 3D-Printed Enclosure & Coffee Shop Beta Validation
- [ ] Single Custom PCB (ESP32-S3) for Small-Batch Production