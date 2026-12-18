# SmartClock — Tactile Dual-Screen Desk Companion

SmartClock is an anti-distraction, physical desk companion and productivity clock powered by an **ESP32**. Inspired by Dieter Rams (Braun) and Teenage Engineering, it replaces smartphone distractions with tactile hardware controls, dual optical displays, direct PWM audio, haptic feedback, and interactive 2D pixel-art Shimeji pets.

---

## Key Features

### Dual-Screen DMA Display Engine (`LovyanGFX`)
* **Upper Display (1.3" 240×240 Round IPS, ST7789 on VSPI / `SPI3_HOST`):**
  * **40 MHz SPI DMA** (`240×80` 3-band 16-bit compositing) behind a smoked acrylic lens.
  * Supports anti-aliased watch dials, SmartScript v2 faces, concurrent saved pixel animations, `240×240` Floyd–Steinberg dithered JPEG photos, and `24×24` 2D Shimeji pets (`3×` crisp pixel scaling).
* **Lower Display (1.8" 128×160 TFT, ST7735S on HSPI / `SPI2_HOST`):**
  * **12 MHz SPI DMA** (`2-band` `128×80` / `160×64` buffer) with shared **5 kHz PWM backlight control on `GPIO 19`**.
  * Supports the diffused `18×32` (`32×18` landscape) RGB LED matrix, concurrent saved pixel animations, `128×160` JPEG photos, and `Pet Mini Dots` (cross-screen 1–2 pixel companion).
* **Per-Screen Manual Color Calibration (`/cal4.dat`):**
  * Independent flash-saved tuning for Upper & Lower screens (`Invert`, `Swap R/B`, `Lower Glass 128×160 vs 132×162`, `X/Y Shift`, `HW VCOM`, `HW Gamma Curve`, `R/G/B Gains`, `Gamma`, `Black Lift`, `Saturation`) with 9 test patterns.

### Interactive 2D Shimeji Characters (Cross-Screen)
* **Built-in & Custom Packs:** `CAT PET`, `ROBO PET`, `SLIME PET`, plus **3 custom 6-state character slots** (`/cpet_0..2.bin`).
* **6 Articulated States:** `Idle`, `Walk` (auto-mirrors left/right), `Jump` (on click), `Fall` (tilt gravity), `Cling` (holds wall when tilted), and `Sleep` (long-press `Zzz`).
* **Cross-Screen Travel (No Mirroring):** When paired with `Pet Mini Dots` on the Lower screen, the character walks off the edge of the Upper screen and drops into the Lower matrix as 1–2 glowing pixels before climbing back up.

### Tactile Controls, Audio & Haptics
* **Knurled Scroll Wheel + Push Switch (`1ms` FreeRTOS debounced):** Turn to move pet / adjust timers / switch themes; Click to jump/toggle/pass turns; Long-press (`1.5s`) to sleep pet, reset timer, or power-save sleep both screens; Hold + Scroll for Volume OSD (`0–100%`).
* **Direct 10-Bit Logarithmic PWM Audio & 8 kHz PCM:** Drives an 8Ω 2W speaker via a 2N2222A NPN stage.
* **Non-Blocking Haptic Engine + Audio-to-Vibe Sync:** Custom 16-step motor patterns (`GPIO 26`) plus **Auto-Link Audio → Vibe** and **1-click audio rhythm mirroring** for synth notes and WAV/MP3 clips.

### Unified Web Studio & Offline Simulator (`studio.html` / `index.html`)
* **Wi-Fi Radar + Offline Simulator Fallback** (`localStorage`-persisted)
* **6 Dedicated Tabs:** `1. Live Clock`, `2. Marketplaces & Visuals`, `3. Sound & WAV Studio`, `4. Haptics Studio`, `5. Characters` (with 16+ preset animations & PNG/GIF sprite import), and `6. Calibration`.