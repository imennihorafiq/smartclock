# SmartClock — Tactile Dual-Screen Desk Companion

SmartClock is an anti-distraction, physical desk companion and productivity clock powered by an **ESP32**. Inspired by Dieter Rams (Braun) and Teenage Engineering, it replaces smartphone distractions with tactile hardware controls, dual optical displays, direct PWM audio, haptic feedback, and interactive PS1-style 3D pets.

---

## Key Features

### Dual-Screen DMA Display Engine (`LovyanGFX`)
* **Upper Display (1.3" 240×240 Round IPS, ST7789 on VSPI / `SPI3_HOST`):**
  * **40 MHz SPI DMA** (`240×80` 3-band 16-bit compositing) behind a smoked acrylic lens.
  * Supports anti-aliased watch dials, SmartScript v2 faces, concurrent saved pixel animations, `240×240` Floyd–Steinberg dithered JPEG photos, and a **real-time PS1 low-poly 3D character engine**.
* **Lower Display (1.8" 128×160 TFT, ST7735S on HSPI / `SPI2_HOST`):**
  * **12 MHz SPI DMA** (`2-band` `128×80` / `160×64` buffer) with shared **5 kHz PWM backlight control on `GPIO 19`**.
  * Supports the diffused `18×32` (`32×18` landscape) RGB LED matrix, concurrent saved pixel animations, `128×160` JPEG photos, and `Pet Mini Dots` (1–3 pixel companion mirroring Upper 3D pets).
* **Per-Screen Manual Color Calibration (`/cal4.dat`):**
  * Independent flash-saved tuning for Upper & Lower screens (`Invert`, `Swap R/B`, `Lower Glass 128×160 vs 132×162`, `X/Y Shift`, `HW VCOM`, `HW Gamma Curve`, `R/G/B Gains`, `Gamma`, `Black Lift`, `Saturation`) with 9 test patterns.

### Tactile Controls, Audio & Haptics
* **Knurled Scroll Wheel + Push Switch (`1ms` FreeRTOS debounced):** Turn to orbit 3D pets / adjust timers / switch themes; Click to jump/trigger/toggle; Long-press (`1.5s`) to sleep pet, reset timer, or power-save sleep both screens; Hold + Scroll for Volume OSD (`0–100%`).
* **Direct 10-Bit Logarithmic PWM Audio & 8 kHz PCM:** Drives an 8Ω 2W speaker via a 2N2222A NPN stage with zero DFPlayer/SD hardware.
* **Non-Blocking Haptic Engine + Audio-to-Vibe Sync:** Custom 16-step motor patterns (`GPIO 26`) plus **Auto-Link Audio → Vibe** and **1-click audio rhythm mirroring** for both synth notes and WAV/MP3 clips.

### Unified Web Studio & Offline Simulator (`studio.html` / `index.html`)
* **Wi-Fi Radar + Offline Simulator Fallback:** Discovers clocks on local Wi-Fi or opens directly into **Simulator Mode** from the Radar screen (`localStorage`-persisted).
* **3×2 Orientation Dock, Marketplaces & Custom App Builder**
* **Creator Studio:** Multi-frame **Pixel Animator** (GIF import/export), **SmartScript v2** editor, **240×240 & 128×160 Photo/Art** uploader with Floyd–Steinberg RGB565 dithering, and **PS1 3D Pet Studio** with `.OBJ` importer.
* **Sound & WAV Studio + Haptics Studio + Screen Calibration Tab**

---

## Hardware Pinout (ESP32 DevKit V1)

| Component | Module Pin | ESP32 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **Upper Screen** *(1.3" ST7789, VSPI)* | `VCC` / `GND` | `3V3` / `GND` | **3.3V only** |
| | `SCL` / `SDA` | `GPIO 18` / `GPIO 23` | `40 MHz` DMA (`SPI_MODE3`, no CS) |
| | `RES` / `DC` / `BLK` | `GPIO 16` / `GPIO 17` / `GPIO 5` | `GPIO 5` = 5 kHz PWM backlight |
| **Lower Screen** *(1.8" ST7735S, HSPI)* | `VCC` / `GND` | `5V (VIN)` / `GND` | `5V` if onboard `662K` regulator is present |
| | `SCL` (`SCK`) / `SDA` (`MOSI`) | `GPIO 14` / `GPIO 13` | `12 MHz` DMA |
| | `CS` / `DC` (`A0`) / `RES` | `GPIO 15` / `GPIO 2` / `GPIO 4` | `GPIO 2` & `15` are strapping pins |
| | `BLK` (`LED`) | **`GPIO 19`** | 5 kHz PWM backlight (auto-dims & sleeps with Upper) |
| **Rotary Encoder** | `A` / `B` / `Common` | `GPIO 32` / `GPIO 33` / `GND` | `10kΩ` pull-ups to `3V3` |
| **Push Switch** | `Terminal 1` / `2` | `GPIO 27` / `GND` | Internal `INPUT_PULLUP` |
| **LDR Sensor** | `Pin 1` / `Pin 2` | `3V3` / `GPIO 34` | `10kΩ` resistor from `GPIO 34` to `GND` |
| **Speaker (8Ω 2W)** | Base Drive | `GPIO 25` | `1kΩ` $\rightarrow$ 2N2222A Base; `10–47Ω` + 1N4148 flyback on `5V` |
| **Vibration Motor** | `IN` / `VCC` / `GND` | `GPIO 26` / `5V` / `GND` | 1 kHz PWM via driver module |
| **Tilt Pot / MPU-6050** | `Wiper` / `SDA,SCL` | `GPIO 35` / `GPIO 21,22` | Temp pot (`35`); MPU-6050 I2C (`21,22`) in Phase 2 |


