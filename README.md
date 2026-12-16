
# SmartClock — Tactile Dual-Screen Desk Companion

SmartClock is an anti-distraction, physical desk companion and productivity clock powered by an **ESP32**. Inspired by Dieter Rams (Braun) and Teenage Engineering, it replaces smartphone distractions with tactile hardware controls, dual optical displays, direct PWM audio, and haptic feedback.

---

## Key Features

### Dual-Screen DMA Display Engine (`LovyanGFX`)
* **Upper Display (1.3" 240×240 Round IPS, ST7789 on VSPI / `SPI3_HOST`):**
  * Runs at **40 MHz SPI with DMA** (`240×80` 3-band 16-bit sprite compositing) behind a dark-tinted/smoked acrylic lens.
  * Smooth anti-aliased dials, progress arcs, custom pixel animations, SmartScript v2 faces, and dithered `240×240` artwork.
* **Lower Display (1.8" 128×160 TFT, ST7735S on HSPI / `SPI2_HOST`):**
  * Runs at **16 MHz SPI with DMA** using a static full-screen `128×160` 16-bit buffer (`lowerBuf`) for flicker-free updates.
  * Emulates a diffused `18×32` (`32×18` landscape) RGB LED matrix behind a 3D-printed honeycomb baffle and frosted diffuser.
* **Per-Screen Manual Color Calibration (`/cal2.dat`):**
  * Independent flash-saved calibration for Upper and Lower panels: Hardware `Invert`, `Swap R/B (BGR)`, `HW VCOM` (`0xBB`/`0xC5`), `HW Gamma Curve` (`0x26`), `R/G/B Gains`, `Gamma`, `Black Lift` (lifts smoked-lens shadows while keeping `#000000` bezel-black), and `Saturation`.
  * 9 built-in test patterns (SMPTE Bars + Grayscale, R/G/B/W solids, 15% Shadow Gray, Gradient/Color Wheel, Alignment Grid & Safe Rings, and Test/Custom Photo).

### Tactile Controls, Audio & Haptics (Zero Touchscreens)
* **Knurled Side Scroll Wheel + Push Switch (`1ms` FreeRTOS debounced):**
  * **Turn:** Adjust timer minutes, cycle themes, or trigger SmartScript `@wheel` actions.
  * **Click:** Start/pause timers, switch chess turns, confirm actions, or trigger `@click`.
  * **Long Press (1.5s):** Reset active timer/counter or toggle sleep/wake.
  * **Hold + Scroll:** Adjust master volume (`0–100%`) with an on-screen OSD bar.
* **Tri-State Orientation Engine:** Detects Upright (`0°`), Left Side (`-90°`), and Right Side (`+90°`) with hysteresis, automatically counter-rotating both screens and switching assigned app pairs.
* **Direct 10-Bit Logarithmic PWM Audio (No SD Card / DFPlayer):** Drives an 8Ω 2W speaker via a 2N2222A NPN stage for zero-lag mechanical ticks, custom melodies, and 8 kHz raw PCM clips.
* **Non-Blocking Haptic Engine:** Drives a 3V coin vibration motor with customizable pulse patterns per action (`Wheel Tick`, `Button Click`, `Timer Alarm`, `Tilt Tick`).
* **Auto-Dimming:** Front LDR (`GPIO 34`) smoothly scales screen backlight for dark rooms or bright cafés.

### Unified Web Studio & Offline Simulator (`studio.html` / `index.html`)
* **Wi-Fi Radar & Offline Simulator Fallback:** Discovers clocks via `smartclock.local`, AP (`192.168.4.1`), saved IP history, or subnet sweep—or launches straight into **Simulator Mode** from the Radar screen when no ESP32 is connected (saved in `localStorage`).
* **3×2 Orientation Dock & Marketplaces:** Drag-and-drop or tap-to-assign Paired Suites (`Desk Clock`, `Pomodoro`, `Chess Clock`, `Egg Timer`, `Stopwatch`, `Box Breathe`), built-in faces, and Custom Timer/Habit Apps.
* **Creator Studio:**
  * **RGB Pixel Animator:** Multi-frame editor (`18×32` Lower & `24×24` Upper) with Pen, Mirror, Bucket, Eraser, Line, Rect, Circle, Lighten, Eyedropper, Onion Skin, and GIF/PNG import & GIF export.
  * **SmartScript v2:** Write/edit live watch faces and interactive tools (`DAYTONA`, `DICE ROLL`, `STRETCH`, `NEON TIME`, `EQUALIZER`, `RAINY CLK`) without recompiling firmware.
  * **240×240 Crisp Photo / Art:** Upload images with **Floyd–Steinberg RGB565 dithering** and round bezel feathering (`3` JPEG slots in LittleFS).
* **Sound & WAV Studio:** Piano roll, step editor, presets, plus browser `.mp3`/`.wav` trimmer, pitch-to-notes converter, and 8 kHz PCM uploader.
* **Haptics Studio:** 11 preset haptic pills and a 16-step pulse editor.
* **Screen Calibration Studio:** Live pattern switcher, per-screen tuning sliders, optical presets (`Smoked Lens`, `Diffuser Boost`, `Warm 2700K`), and custom calibration image uploader.

---

## Repository Structure

```text
├── firmware/
│   └── smartclock_esp32/
│       └── smartclock_esp32.ino   # ESP32 firmware (LovyanGFX DMA, LittleFS, REST API)
├── hardware/
│   └── 3d_models/
│       ├── BodyV0.1.stl           # Main tombstone enclosure
│       └── ScrollWheelV0.1.stl    # Side thumb scroll wheel
├── media/                         # Sample GIF animations
├── web-studio/
│   └── studio.html                # Full Radar + Live ESP32 Studio + Simulator
├── index.html                     # Standalone Simulator / GitHub Pages entry
└── README.md
```

---

## Hardware Pinout (ESP32 DevKit V1)

| Component | Module Pin | ESP32 GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **Upper Screen** *(1.3" ST7789, VSPI)* | `VCC` / `GND` | `3V3` / `GND` | **3.3V only** |
| | `SCL` / `SDA` | `GPIO 18` / `GPIO 23` | `40 MHz` DMA (`SPI_MODE3`, no CS) |
| | `RES` / `DC` / `BLK` | `GPIO 16` / `GPIO 17` / `GPIO 5` | `GPIO 5` = 5 kHz PWM backlight |
| **Lower Screen** *(1.8" ST7735S, HSPI)* | `VCC` / `GND` | `5V (VIN)` / `GND` | `5V` if onboard `662K` regulator is present |
| | `SCL` (`SCK`) / `SDA` (`MOSI`) | `GPIO 14` / `GPIO 13` | `16 MHz` DMA |
| | `CS` / `DC` (`A0`) / `RES` | `GPIO 15` / `GPIO 2` / `GPIO 4` | `GPIO 2` & `15` are boot strapping pins |
| | `BLK` (`LED`) | `3V3` | Constant backlight rail |
| **Rotary Encoder** | `A` / `B` / `Common` | `GPIO 32` / `GPIO 33` / `GND` | `10kΩ` pull-ups to `3V3` |
| **Push Switch** | `Terminal 1` / `2` | `GPIO 27` / `GND` | Uses internal `INPUT_PULLUP` |
| **LDR Sensor** | `Pin 1` / `Pin 2` | `3V3` / `GPIO 34` | `10kΩ` divider resistor from `GPIO 34` to `GND` |
| **Speaker (8Ω 2W)** | Base Drive | `GPIO 25` | `GPIO 25` $\rightarrow$ `1kΩ` $\rightarrow$ 2N2222A Base, Emitter $\rightarrow$ `GND`, Collector $\rightarrow$ Spk `-`, Spk `+` $\rightarrow$ `10–47Ω` $\rightarrow$ `5V` + 1N4148 flyback diode |
| **Vibration Motor** | `IN` / `VCC` / `GND` | `GPIO 26` / `5V` / `GND` | 1 kHz PWM via transistor/driver module |
| **Tilt Pot (Temp)** | `Wiper` | `GPIO 35` | `B10K` pot (`3V3` / `GND`); replaced by MPU-6050 in Phase 2 |
| **MPU-6050 (Phase 2)** | `SDA` / `SCL` | `GPIO 21` / `GPIO 22` | `3V3` / `GND` I2C motion upgrade |

### Portable Power Circuit (Phase 2)
* `14500 3.7V 1000mAh Li-ion` $\rightarrow$ `TP4056` (`B+`/`B-`) $\rightarrow$ SPDT Slide Switch (`OUT+`) $\rightarrow$ `MT3608` Boost Converter (**pre-tuned to `5.0V`**) $\rightarrow$ ESP32 `VIN` / `GND`.

---

## Setup & Usage

### 1. Firmware (ESP32)
1. Install **`LovyanGFX`** (by lovyan03) in the Arduino IDE Library Manager.
2. Select **ESP32 Dev Module** (default 4 MB flash with LittleFS partition).
3. Update `WIFI_SSID` and `WIFI_PASS` in `firmware/smartclock_esp32/smartclock_esp32.ino`.
4. Flash to the ESP32 *(if flashing stalls while the lower display is wired, temporarily unplug `GPIO 2` or hold the `BOOT` button)*.
   * *(If long jumper wires cause display artifacts, lower `TFT1_FREQ` to `24000000` or `TFT2_FREQ` to `8000000` at the top of the `.ino`.)*

### 2. Web Studio & Simulator
* **Connect to Hardware:** Open `web-studio/studio.html` locally via `file://` or `http://` on the same Wi-Fi network (or connect to the fallback `SmartClock-Proto` AP at `192.168.4.1`).
* **Offline Simulator:** Click **"ESP32 isn't available right now — Open Simulator Mode"** on the Radar screen (works offline and on `https://` static hosts like GitHub Pages/Vercel).

---

## Roadmap

* **Phase 1 — OS, Display Engine & Web Studio (Done):** Multi-orientation firmware, `LovyanGFX` dual-bus DMA engine, per-screen calibration, 10-bit PWM audio & haptics, Piskel animator, SmartScript v2, dithered photo pills, and unified Radar/Simulator UI.
* **Phase 2 — Wireless Handheld Prototype (Current):** Swap `GPIO 35` pot for `MPU-6050` (`21/22`), wire battery power (`14500` + `TP4056` + `MT3608`), assemble optical stack + `BodyV0.1.stl` / `ScrollWheelV0.1.stl`, and validate battery/thermal runtime.
* **Phase 3 — Field Validation & Café Pilots (Next):** Deploy prototype units in university cafés with base QR codes linking to the hosted web simulator.
* **Phase 4 — Custom PCB & Launch (Future):** Single custom `ESP32-S3-WROOM-1` PCB (PSRAM, USB-C, onboard PMIC, `MAX98357A` I2S amp, integrated IMU) for small-batch manufacturing.