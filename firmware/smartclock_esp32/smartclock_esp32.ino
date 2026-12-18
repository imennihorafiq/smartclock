#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <SPI.h>
#include <FS.h>
#include <LittleFS.h>
#include <LovyanGFX.hpp>
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include <time.h>
#include <math.h>

// ================= USER WIFI SETTINGS =================
const char* WIFI_SSID = "Praxadnoy_2.4_2.4GHz";
const char* WIFI_PASS = "bratgoturbaxdauzundu";

// ================= UPPER SCREEN (1.3" 240x240 ST7789 on VSPI / SPI3) =================
#define TFT_SCK    18
#define TFT_MOSI   23
#define TFT_RES    16
#define TFT_DC     17
#define TFT_BLK    5
#define TFT1_FREQ  40000000
#define TFT1_ROT_OFFSET 0

// ================= LOWER SCREEN (1.8" 128x160 ST7735S on HSPI / SPI2) =================
#define TFT2_SCK   14
#define TFT2_MOSI  13
#define TFT2_CS    15
#define TFT2_DC    2
#define TFT2_RES   4
#define TFT2_BLK   19
#define TFT2_FREQ  12000000
#define TFT2_ROT_OFFSET 0

// ================= SENSORS, CONTROLS, AUDIO & HAPTICS =================
#define LDR_PIN        34
#define LDR_DARK_VAL   1500
#define LDR_BRIGHT_VAL 3400
#define GYRO_POT_PIN   35
#define ENC_A          32
#define ENC_B          33
#define BTN_PIN        27
#define EDGES_PER_NOTCH 2
#define SPEAKER_PIN    25
#define VIBE_PIN       26

#define ST77XX_BLACK 0x0000
#define ST77XX_WHITE 0xFFFF

#define MAX_SFX_STEPS   36
#define MAX_VIBE_STEPS  16
#define MAX_WAV_BYTES   16000
#define MAX_CUSTOM_APPS 6
#define MAX_SAVED_ANIMS 6
#define MAX_ANIM_FRAMES 8
#define MAX_CODE_PILLS  4
#define MAX_CODE_LEN    650
#define MAX_PHOTOS      3
#define MAX_CUSTOM_PETS 3
#define CHAR_STATES     6  // 0=IDLE, 1=WALK, 2=JUMP, 3=FALL, 4=CLING, 5=SLEEP
#define CHAR_FRAMES     2

// ================= ALL STRUCT DEFINITIONS =================
struct ScreenCal {
  uint8_t invert;
  uint8_t bgr;
  uint8_t vcom;
  uint8_t gammaPreset;
  uint8_t rGain;
  uint8_t gGain;
  uint8_t bGain;
  uint8_t gamma100;
  uint8_t blackLift;
  uint8_t sat;
  uint8_t geom;
  int8_t  offX;
  int8_t  offY;
};
struct CalStore { uint8_t magic; ScreenCal scr[2]; };

struct ToneStep { uint16_t freq; uint8_t duty; uint16_t ms; };
struct SfxSlot  { char name[15]; uint8_t mode; uint8_t count; ToneStep steps[MAX_SFX_STEPS]; };
struct SfxStore { uint8_t magic; SfxSlot slots[4]; };

struct VibeStep  { uint8_t pwr; uint16_t ms; };
struct VibeSlot  { char name[15]; uint8_t count; VibeStep steps[MAX_VIBE_STEPS]; };
struct VibeStore { uint8_t magic; uint8_t enabled; uint8_t strength; uint8_t autoSync; VibeSlot slots[4]; };

struct CustomApp { char name[13]; uint8_t type; uint8_t target; uint8_t colorIdx; };
struct AppStore  { uint8_t magic; uint8_t count; CustomApp apps[MAX_CUSTOM_APPS]; };
struct LayoutConfig { uint8_t magic; uint8_t upper[3]; uint8_t lower[3]; };
struct AnimMeta  { char name[13]; uint8_t target; uint8_t len; uint8_t fps; uint8_t partner; };
struct AnimIndex { uint8_t magic; uint8_t count; AnimMeta items[MAX_SAVED_ANIMS]; };
struct CodeMeta  { uint8_t magic; uint8_t count; char names[MAX_CODE_PILLS][13]; uint8_t partners[MAX_CODE_PILLS]; };
struct PhotoMeta { char name[13]; uint8_t valid; uint8_t partner; };
struct PhotoIndex{ uint8_t magic; PhotoMeta items[MAX_PHOTOS]; };
struct PetIndex  { uint8_t magic; PhotoMeta items[MAX_CUSTOM_PETS]; };

struct CharPack {
  char name[13];
  uint8_t fps;
  uint8_t partner;
  uint16_t frames[CHAR_STATES][CHAR_FRAMES][576];
};

struct UpperCanvas {
  lgfx::LGFX_Sprite* s;
  int16_t ox, oy;
  UpperCanvas(lgfx::LGFX_Sprite* sp, int16_t xOff, int16_t yOff) : s(sp), ox(xOff), oy(yOff) {}
  void fillScreen(uint16_t c) { s->fillScreen(c); }
  void drawPixel(int x, int y, uint16_t c) { s->drawPixel(x + ox, y - oy, c); }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) { s->drawLine(x0 + ox, y0 - oy, x1 + ox, y1 - oy, c); }
  void drawWideLine(int x0, int y0, int x1, int y1, float w, uint16_t c) { s->drawWideLine(x0 + ox, y0 - oy, x1 + ox, y1 - oy, w, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) { s->drawRect(x + ox, y - oy, w, h, c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) { s->fillRect(x + ox, y - oy, w, h, c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { s->drawRoundRect(x + ox, y - oy, w, h, r, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { s->fillRoundRect(x + ox, y - oy, w, h, r, c); }
  void drawCircle(int x, int y, int r, uint16_t c) { s->drawCircle(x + ox, y - oy, r, c); }
  void fillCircle(int x, int y, int r, uint16_t c) { s->fillCircle(x + ox, y - oy, r, c); }
  void fillSmoothCircle(int x, int y, int r, uint16_t c) { s->fillSmoothCircle(x + ox, y - oy, r, c); }
  void fillArc(int x, int y, int r0, int r1, float a0, float a1, uint16_t c) { s->fillArc(x + ox, y - oy, r0, r1, a0, a1, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) { s->fillTriangle(x0 + ox, y0 - oy, x1 + ox, y1 - oy, x2 + ox, y2 - oy, c); }
  void setTextSize(float sz) { s->setTextSize(sz); }
  void setTextColor(uint16_t fg) { s->setTextColor(fg); }
  void setTextColor(uint16_t fg, uint16_t bg) { s->setTextColor(fg, bg); }
  void setCursor(int x, int y) { s->setCursor(x + ox, y - oy); }
  void print(const String& txt) { s->print(txt); }
  void print(const char* txt) { s->print(txt); }
  void drawJpgMem(const uint8_t* data, uint32_t len, int x, int y) { s->drawJpg(data, len, x + ox, y - oy); }
};

// ================= LOVYANGFX DUAL DMA DEVICES =================
class LGFX_Upper : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 _panel;
  lgfx::Bus_SPI      _bus;
public:
  LGFX_Upper(void) {
    {
      auto cfg = _bus.config();
      cfg.spi_host    = SPI3_HOST;
      cfg.spi_mode    = 3;
      cfg.freq_write  = TFT1_FREQ;
      cfg.freq_read   = 16000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = TFT_SCK;
      cfg.pin_mosi    = TFT_MOSI;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = TFT_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs       = -1;
      cfg.pin_rst      = TFT_RES;
      cfg.pin_busy     = -1;
      cfg.panel_width  = 240;
      cfg.panel_height = 240;
      cfg.offset_x     = 0;
      cfg.offset_y     = 0;
      cfg.readable     = false;
      cfg.invert       = false;
      cfg.rgb_order    = false; // Standard R/B alignment on Upper ST7789
      cfg.dlen_16bit   = false;
      cfg.bus_shared   = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

class LGFX_Lower : public lgfx::LGFX_Device {
  lgfx::Panel_ST7735S _panel;
  lgfx::Bus_SPI       _bus;
public:
  LGFX_Lower(void) {
    {
      auto cfg = _bus.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = TFT2_FREQ;
      cfg.freq_read   = 8000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = TFT2_SCK;
      cfg.pin_mosi    = TFT2_MOSI;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = TFT2_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs        = TFT2_CS;
      cfg.pin_rst       = TFT2_RES;
      cfg.pin_busy      = -1;
      cfg.memory_width  = 128;
      cfg.memory_height = 160;
      cfg.panel_width   = 128;
      cfg.panel_height  = 160;
      cfg.offset_x      = 0;
      cfg.offset_y      = 0;
      cfg.readable      = false;
      cfg.invert        = false;
      cfg.rgb_order     = true;
      cfg.dlen_16bit    = false;
      cfg.bus_shared    = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }

  void setGeom(uint8_t mode) {
    auto cfg = _panel.config();
    if (mode == 1) {
      cfg.memory_width = 132; cfg.memory_height = 162;
      cfg.panel_width  = 128; cfg.panel_height  = 160;
      cfg.offset_x = 2; cfg.offset_y = 1;
    } else {
      cfg.memory_width = 128; cfg.memory_height = 160;
      cfg.panel_width  = 128; cfg.panel_height  = 160;
      cfg.offset_x = 0; cfg.offset_y = 0;
    }
    _panel.config(cfg);
  }
};

// ================= GLOBAL STATE & OBJECTS =================
LGFX_Upper tft;
LGFX_Lower tft2;
lgfx::LGFX_Sprite spr1(&tft);
lgfx::LGFX_Sprite spr2(&tft2);
uint16_t* lowerBuf = nullptr;
bool spr1BigEndian = true, spr2BigEndian = true;

WebServer server(80);
char devName[17] = "MY SMARTCLOCK";
String devId = "";

CalStore calStore;
uint8_t lutR[2][32], lutG[2][64], lutB[2][32];
int calPattern = 0, calTarget = 0;

bool isMuted = false;
int masterVol = 80;
bool vibeEnabled = true;
int masterVibe = 100;
bool vibeAutoSync = false;
bool volOsdActive = false;
unsigned long volOsdUntil = 0;
bool volChangedWhileHeld = false;

unsigned long lastTickAudioTime = 0, lastTickVibeTime = 0, sndSeq = 0;
int lastSnd = 0;

bool autoBrightness = true;
float smoothedLDR = 2000.0;
int currentBrightness = 200;
unsigned long lastLdrReadTime = 0;

float smoothedPot = 2048.0;
int lastPotZone = 0, currentTiltAngle = 0, lastTiltSoundAngle = 0;
unsigned long lastPotReadTime = 0;

int currentOri = 0;
bool screenOn = true, needsFullRedraw = true, needsPartialRedraw = false;
bool lowerNeedsFullRedraw = true;
int themeIdx = 0;

unsigned long lastSecondTick = 0;
int clockHour = 20, clockMin = 0, clockSec = 0, clockDow = 3, clockDate = 9;
bool ntpEnabled = false;

int pomoSetMinutes = 25, pomoBreakMinutes = 5, pomoSecondsLeft = 25 * 60;
bool pomoIsBreak = false, pomoRunning = false;
int swSeconds = 0; bool swRunning = false;
int chessSetMinutes = 5, chessWhiteSec = 300, chessBlackSec = 300, chessTurn = 0;
bool chessRunning = false, chessTimeUp = false;
int eggSetMinutes = 4, eggSecondsLeft = 240; bool eggRunning = false;
bool breathRunning = false; int breathTick = 0;

portMUX_TYPE encMux = portMUX_INITIALIZER_UNLOCKED;
volatile int pendingNotches = 0;
const int8_t ENC_STATES[16] = { 0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0 };
int lastScrollDir = 0;
unsigned long lastScrollTime = 0;
bool lastBtnReading = HIGH, holdTriggered = false;
unsigned long btnPressTime = 0;

SfxStore sfxStore;
SfxSlot previewSlot;
bool activeIsPreview = false;
int activeSlotIdx = -1, sfxStep = 0;
unsigned long sfxStepStart = 0;

VibeStore vibeStore;
VibeSlot vibePreview;
bool vibeIsPreview = false;
int activeVibeIdx = -1, vibeStep = 0;
unsigned long vibeStepStart = 0;

uint8_t* wavBuf = nullptr;
int loadedWavSlot = -1;
uint32_t loadedWavLen = 0;
esp_timer_handle_t pcmTimer = nullptr;
volatile uint32_t pcmPos = 0;
volatile bool pcmPlaying = false;

AppStore store;
LayoutConfig layout;
AnimIndex animIdx;
CodeMeta uCodeMeta, lCodeMeta;
PhotoIndex photoIdx, lPhotoIdx;
PetIndex petIdx;

char uScripts[MAX_CODE_PILLS][MAX_CODE_LEN];
char lScripts[MAX_CODE_PILLS][MAX_CODE_LEN];
int  uCodeVal[MAX_CODE_PILLS] = {1, 1, 0, 0};
bool uCodeRun[MAX_CODE_PILLS] = {false};

uint16_t* animBufU = nullptr;
uint16_t* animBufL = nullptr;
int loadedAnimSlotU = -1, loadedAnimSlotL = -1;
int upAnimFrame = 0, loAnimFrame = 0;
unsigned long lastUpAnimTick = 0, lastLoAnimTick = 0;
bool upAnimPlaying = true;
int custVal[MAX_CUSTOM_APPS] = {0};
bool custRun[MAX_CUSTOM_APPS] = {false};

uint16_t matBuf[32][32];

const uint16_t PIX_PALETTE[8] = { 0x0000, 0xFFFF, 0xFD20, 0x07FF, 0xF81F, 0x07E0, 0xF800, 0xFFE0 };
const uint16_t ACCENT_COLORS[5] = { 0xFD20, 0x07FF, 0xF81F, 0x07E0, 0xFFE0 };
const uint8_t FONT_5X7[11][7] = {
  {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{31,2,4,2,1,17,14},{2,6,10,18,31,2,2},
  {31,16,30,1,1,17,14},{6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,2,12},{0,2,2,0,2,2,0}
};

// 2D Shimeji Character state (crosses between Upper zone 0 and Lower zone 1)
CharPack* activeCharPack = nullptr;
int loadedCharId = -1;
uint8_t petZone = 0, petState = 0, petAnimF = 0;
bool petFlipX = false, petSleeping = false;
float petX = 0.0f, petY = 14.0f, petVx = 0.0f, petVy = 0.0f;
float lPetX = 9.0f, lPetY = 2.0f, lPetVx = 0.6f, lPetVy = 0.0f;
float petHappyT = 0.0f;
unsigned long lastPetFrameMs = 0, lastPetAnimMs = 0, petZoneEnteredMs = 0;

// ================= CALIBRATION HELPERS =================
void saveCalFS() { File f = LittleFS.open("/cal4.dat", "w"); if (f) { f.write((uint8_t*)&calStore, sizeof(calStore)); f.close(); } }

void rebuildCalLut(int s) {
  ScreenCal& c = calStore.scr[s];
  float gm = constrain((int)c.gamma100, 60, 180) / 100.0f;
  float lift = constrain((int)c.blackLift, 0, 40);
  auto fillCh = [&](int steps, uint8_t gainPct, uint8_t* out) {
    float g = constrain((int)gainPct, 50, 150) / 100.0f;
    for (int i = 0; i < steps; i++) {
      float n = (float)i / (steps - 1);
      float v = (lift + (255.0f - lift) * powf(n, gm)) * g;
      out[i] = (uint8_t)constrain((int)roundf(v), 0, 255);
    }
  };
  fillCh(32, c.rGain, lutR[s]);
  fillCh(64, c.gGain, lutG[s]);
  fillCh(32, c.bGain, lutB[s]);
}

void applyHwPanelCal(int s) {
  lgfx::LGFX_Device* dev = (s == 0) ? (lgfx::LGFX_Device*)&tft : (lgfx::LGFX_Device*)&tft2;
  dev->invertDisplay(calStore.scr[s].invert != 0);
  dev->startWrite();
  static const uint8_t gCurves[4] = {0x01, 0x02, 0x04, 0x08};
  dev->writeCommand(0x26);
  dev->writeData(gCurves[calStore.scr[s].gammaPreset & 3]);
  if (calStore.scr[s].vcom <= 63) {
    dev->writeCommand(s == 0 ? 0xBB : 0xC5);
    dev->writeData(calStore.scr[s].vcom);
  }
  dev->endWrite();
}

void seedDefaultCal() {
  calStore.magic = 0xC4;
  calStore.scr[0] = {1, 0, 255, 0, 100, 100, 100, 100, 0, 100, 0, 0, 0};
  calStore.scr[1] = {0, 0, 255, 0, 100, 100, 100, 100, 0, 100, 0, 0, 0};
  saveCalFS();
}

bool calIsNeutral(int s) {
  const ScreenCal& c = calStore.scr[s];
  return c.bgr == 0 && c.rGain == 100 && c.gGain == 100 && c.bGain == 100 &&
         c.gamma100 == 100 && c.blackLift == 0 && c.sat == 100;
}

inline uint16_t cal565(uint16_t c, int s) {
  if (c == 0) return 0;
  uint8_t r = lutR[s][(c >> 11) & 31];
  uint8_t g = lutG[s][(c >> 5)  & 63];
  uint8_t b = lutB[s][c & 31];
  int sat = calStore.scr[s].sat;
  if (sat != 100) {
    int l = (r * 77 + g * 150 + b * 29) >> 8;
    r = (uint8_t)constrain(l + (((int)r - l) * sat) / 100, 0, 255);
    g = (uint8_t)constrain(l + (((int)g - l) * sat) / 100, 0, 255);
    b = (uint8_t)constrain(l + (((int)b - l) * sat) / 100, 0, 255);
  }
  if (calStore.scr[s].bgr) { uint8_t t = r; r = b; b = t; }
  uint16_t out = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  return out ? out : 0x0821;
}

void applyCalToSprite(lgfx::LGFX_Sprite& sp, int s, bool isBigEnd) {
  if (calIsNeutral(s)) return;
  uint16_t* buf = (uint16_t*)sp.getBuffer();
  if (!buf) return;
  uint32_t cnt = (uint32_t)sp.width() * sp.height();
  if (isBigEnd) {
    for (uint32_t i = 0; i < cnt; i++) { uint16_t c = __builtin_bswap16(buf[i]); if (c) buf[i] = __builtin_bswap16(cal565(c, s)); }
  } else {
    for (uint32_t i = 0; i < cnt; i++) { uint16_t c = buf[i]; if (c) buf[i] = cal565(c, s); }
  }
}

// ================= BACKLIGHT & ENCODER =================
void setupBacklightPWM() {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(TFT_BLK, 5000, 8);
    ledcAttach(TFT2_BLK, 5000, 8);
  #else
    ledcSetup(0, 5000, 8); ledcAttachPin(TFT_BLK, 0);
    ledcSetup(1, 5000, 8); ledcAttachPin(TFT2_BLK, 1);
  #endif
}

void setBacklightPWM(uint8_t duty) {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(TFT_BLK, duty);
    ledcWrite(TFT2_BLK, duty);
  #else
    ledcWrite(0, duty);
    ledcWrite(1, duty);
  #endif
}

void encoderTask(void* pv) {
  uint8_t histA = 0xFF, histB = 0xFF;
  uint8_t cleanA = digitalRead(ENC_A), cleanB = digitalRead(ENC_B);
  uint8_t prevAB = (cleanA << 1) | cleanB;
  int8_t accum = 0;
  for (;;) {
    histA = (histA << 1) | digitalRead(ENC_A);
    histB = (histB << 1) | digitalRead(ENC_B);
    if ((histA & 0x07) == 0x07) cleanA = 1; else if ((histA & 0x07) == 0x00) cleanA = 0;
    if ((histB & 0x07) == 0x07) cleanB = 1; else if ((histB & 0x07) == 0x00) cleanB = 0;
    uint8_t currAB = (cleanA << 1) | cleanB;
    if (currAB != prevAB) {
      int8_t d = ENC_STATES[(prevAB << 2) | currAB];
      prevAB = currAB;
      if (d != 0) {
        accum += d;
        if (accum >= EDGES_PER_NOTCH) { portENTER_CRITICAL(&encMux); pendingNotches++; portEXIT_CRITICAL(&encMux); accum = 0; }
        else if (accum <= -EDGES_PER_NOTCH) { portENTER_CRITICAL(&encMux); pendingNotches--; portEXIT_CRITICAL(&encMux); accum = 0; }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

// ================= AUDIO & HAPTICS =================
float getVolCurve() {
  if (masterVol <= 0 || isMuted) return 0.0f;
  return powf(masterVol / 100.0f, 2.4f);
}

void setSpeakerPWM(uint16_t freq, uint8_t duty8) {
  float gain = getVolCurve();
  if (freq == 0 || duty8 == 0 || gain <= 0.0f) {
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcWrite(SPEAKER_PIN, 0);
    #else
      ledcWrite(2, 0);
    #endif
  } else {
    uint16_t scaled10 = max(1, (int)roundf((duty8 * 4.0f) * gain));
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcChangeFrequency(SPEAKER_PIN, freq, 10);
      ledcWrite(SPEAKER_PIN, scaled10);
    #else
      ledcChangeFrequency(2, freq, 10);
      ledcWrite(2, scaled10);
    #endif
  }
}

void setVibePWM(uint8_t pwr) {
  if (!vibeEnabled || masterVibe <= 0 || pwr == 0) {
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcWrite(VIBE_PIN, 0);
    #else
      ledcWrite(4, 0);
    #endif
  } else {
    uint8_t scaled = max(40, (int)((uint16_t(pwr) * masterVibe) / 100));
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcWrite(VIBE_PIN, scaled);
    #else
      ledcWrite(4, scaled);
    #endif
  }
}

void pcmTimerCb(void* arg) {
  if (!pcmPlaying || !wavBuf) return;
  if (pcmPos >= loadedWavLen) {
    pcmPlaying = false;
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcWrite(SPEAKER_PIN, 0);
    #else
      ledcWrite(2, 0);
    #endif
    return;
  }
  uint16_t maxD10 = (uint16_t)(600.0f * getVolCurve());
  uint16_t duty10 = (wavBuf[pcmPos++] * maxD10) >> 8;
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(SPEAKER_PIN, duty10);
  #else
    ledcWrite(2, duty10);
  #endif
}

void setupAudioAndVibePWM() {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(SPEAKER_PIN, 2000, 10); ledcWrite(SPEAKER_PIN, 0);
    ledcAttach(VIBE_PIN, 1000, 8);     ledcWrite(VIBE_PIN, 0);
  #else
    ledcSetup(2, 2000, 10); ledcAttachPin(SPEAKER_PIN, 2); ledcWrite(2, 0);
    ledcSetup(4, 1000, 8);  ledcAttachPin(VIBE_PIN, 4);    ledcWrite(4, 0);
  #endif
  esp_timer_create_args_t targs = {}; targs.callback = &pcmTimerCb; targs.name = "pcm";
  esp_timer_create(&targs, &pcmTimer);
}

void stopAllAudio() {
  activeSlotIdx = -1; activeIsPreview = false; pcmPlaying = false;
  if (pcmTimer && esp_timer_is_active(pcmTimer)) esp_timer_stop(pcmTimer);
  setSpeakerPWM(0, 0);
}

String wavFilePath(int idx) { return "/wav_" + String(idx) + ".pcm"; }

bool loadWavSlotFS(int idx) {
  if (!wavBuf || idx < 0 || idx > 3) return false;
  if (loadedWavSlot == idx && loadedWavLen > 0) return true;
  File f = LittleFS.open(wavFilePath(idx), "r");
  if (f && f.size() > 0 && f.size() <= MAX_WAV_BYTES) {
    loadedWavLen = f.size(); f.read(wavBuf, loadedWavLen); f.close(); loadedWavSlot = idx; return true;
  }
  if (f) f.close();
  return false;
}

void saveSfxFS()  { File f = LittleFS.open("/sfx2.dat", "w");  if (f) { f.write((uint8_t*)&sfxStore, sizeof(sfxStore)); f.close(); } }
void saveVibeFS() { vibeStore.enabled = vibeEnabled ? 1 : 0; vibeStore.strength = masterVibe; vibeStore.autoSync = vibeAutoSync ? 1 : 0; File f = LittleFS.open("/vibe2.dat", "w"); if (f) { f.write((uint8_t*)&vibeStore, sizeof(vibeStore)); f.close(); } }
void saveVolFS()  { File f = LittleFS.open("/vol.dat", "w");   if (f) { f.write((uint8_t)masterVol); f.close(); } }
void loadVolFS()  { if (LittleFS.exists("/vol.dat"))  { File f = LittleFS.open("/vol.dat", "r");  if (f && f.size() == 1) masterVol = constrain(f.read(), 0, 100); if (f) f.close(); } }
void saveNameFS() { File f = LittleFS.open("/name.dat", "w");  if (f) { f.print(devName); f.close(); } }
void loadNameFS() { if (LittleFS.exists("/name.dat")) { File f = LittleFS.open("/name.dat", "r"); if (f) { size_t n = f.readBytes(devName, 16); devName[n] = 0; f.close(); } } }

void seedDefaultSfx() {
  sfxStore.magic = 0xF2;
  memset(sfxStore.slots, 0, sizeof(sfxStore.slots));
  strcpy(sfxStore.slots[0].name, "Bassy Thock");    sfxStore.slots[0].mode = 0; sfxStore.slots[0].count = 2; sfxStore.slots[0].steps[0] = {420,110,2}; sfxStore.slots[0].steps[1] = {145,128,3};
  strcpy(sfxStore.slots[1].name, "2-Stage Switch"); sfxStore.slots[1].mode = 0; sfxStore.slots[1].count = 3; sfxStore.slots[1].steps[0] = {180,128,6}; sfxStore.slots[1].steps[1] = {0,0,4}; sfxStore.slots[1].steps[2] = {340,115,5};
  strcpy(sfxStore.slots[2].name, "Warm Marimba");   sfxStore.slots[2].mode = 0; sfxStore.slots[2].count = 9;
  ToneStep alm[9] = {{262,125,75},{330,125,75},{392,125,75},{523,128,130},{0,0,65},{262,125,75},{330,125,75},{392,125,75},{523,128,190}};
  memcpy(sfxStore.slots[2].steps, alm, sizeof(alm));
  strcpy(sfxStore.slots[3].name, "Tilt Tick");      sfxStore.slots[3].mode = 0; sfxStore.slots[3].count = 2; sfxStore.slots[3].steps[0] = {380,95,2}; sfxStore.slots[3].steps[1] = {135,115,3};
  saveSfxFS();
}

void seedDefaultVibe() {
  vibeStore.magic = 0x72; vibeEnabled = true; masterVibe = 100; vibeAutoSync = false;
  memset(vibeStore.slots, 0, sizeof(vibeStore.slots));
  strcpy(vibeStore.slots[0].name, "iPod Click");   vibeStore.slots[0].count = 1; vibeStore.slots[0].steps[0] = {220, 16};
  strcpy(vibeStore.slots[1].name, "2-Stage Tap");  vibeStore.slots[1].count = 3; vibeStore.slots[1].steps[0] = {255, 18}; vibeStore.slots[1].steps[1] = {0, 22}; vibeStore.slots[1].steps[2] = {170, 12};
  strcpy(vibeStore.slots[2].name, "Triple Alert"); vibeStore.slots[2].count = 5; vibeStore.slots[2].steps[0] = {255, 160}; vibeStore.slots[2].steps[1] = {0, 90}; vibeStore.slots[2].steps[2] = {255, 160}; vibeStore.slots[2].steps[3] = {0, 90}; vibeStore.slots[2].steps[4] = {255, 220};
  strcpy(vibeStore.slots[3].name, "Soft Ratchet"); vibeStore.slots[3].count = 1; vibeStore.slots[3].steps[0] = {180, 13};
  saveVibeFS();
}

void buildVibeFromAudioSlot(int slotIdx, VibeSlot& dst) {
  slotIdx = constrain(slotIdx, 0, 3);
  const SfxSlot& sl = sfxStore.slots[slotIdx];
  snprintf(dst.name, 15, "A:%s", sl.name);
  dst.count = 0;

  if (sl.mode == 1 && loadWavSlotFS(slotIdx) && loadedWavLen > 0) {
    uint8_t chunks = min(14, max(1, (int)(loadedWavLen / 480)));
    uint32_t stepSz = loadedWavLen / chunks;
    uint16_t chunkMs = max(20, (int)((stepSz * 1000UL) / 8000UL));
    for (uint8_t c = 0; c < chunks && dst.count < MAX_VIBE_STEPS; c++) {
      uint32_t peak = 0;
      for (uint32_t i = c * stepSz; i < (c + 1) * stepSz && i < loadedWavLen; i++) {
        uint32_t d = abs((int)wavBuf[i] - 128);
        if (d > peak) peak = d;
      }
      uint8_t pwr = (peak > 14) ? (uint8_t)constrain(map((int)peak, 14, 127, 110, 255), 0, 255) : 0;
      if (dst.count > 0 && ((dst.steps[dst.count - 1].pwr > 0) == (pwr > 0))) {
        dst.steps[dst.count - 1].ms = min(2000, dst.steps[dst.count - 1].ms + chunkMs);
        if (pwr > dst.steps[dst.count - 1].pwr) dst.steps[dst.count - 1].pwr = pwr;
      } else dst.steps[dst.count++] = {pwr, chunkMs};
    }
  } else {
    int stride = max(1, (int)((sl.count + MAX_VIBE_STEPS - 1) / MAX_VIBE_STEPS));
    for (int i = 0; i < sl.count && dst.count < MAX_VIBE_STEPS; i += stride) {
      uint32_t totalMs = 0; uint8_t maxPwr = 0;
      for (int k = i; k < i + stride && k < sl.count; k++) {
        totalMs += sl.steps[k].ms;
        if (sl.steps[k].freq > 0 && sl.steps[k].duty > 0) {
          uint8_t p = (uint8_t)constrain(map((int)sl.steps[k].duty, 1, 128, 100, 255), 90, 255);
          if (p > maxPwr) maxPwr = p;
        }
      }
      uint16_t ms = (uint16_t)constrain((int)totalMs, (maxPwr > 0 ? 12 : 1), 2000);
      if (dst.count > 0 && ((dst.steps[dst.count - 1].pwr > 0) == (maxPwr > 0))) {
        dst.steps[dst.count - 1].ms = min(2000, dst.steps[dst.count - 1].ms + ms);
        if (maxPwr > dst.steps[dst.count - 1].pwr) dst.steps[dst.count - 1].pwr = maxPwr;
      } else dst.steps[dst.count++] = {maxPwr, ms};
    }
  }
}

void triggerVibe(int slotIdx, bool usePreview, int trackNum, bool isShortTick = false) {
  if (!vibeEnabled || masterVibe <= 0) return;
  if (isShortTick) {
    unsigned long minGap = (trackNum == 4) ? 45 : 15;
    if (millis() - lastTickVibeTime < minGap) return;
    lastTickVibeTime = millis();
  }
  const VibeSlot* vs = usePreview ? &vibePreview : &vibeStore.slots[constrain(slotIdx, 0, 3)];
  if (vs->count > 0) {
    vibeIsPreview = usePreview; activeVibeIdx = usePreview ? 0 : constrain(slotIdx, 0, 3);
    vibeStep = 0; vibeStepStart = millis(); setVibePWM(vs->steps[0].pwr);
  }
}

void triggerSfx(int slotIdx, bool usePreview, int trackNum, bool isShortTick = false) {
  if (isMuted || masterVol == 0) return;
  if (isShortTick) {
    unsigned long minGap = (trackNum == 4) ? 45 : 12;
    if (millis() - lastTickAudioTime < minGap) return;
    lastTickAudioTime = millis();
  }
  lastSnd = trackNum; sndSeq++; stopAllAudio();
  const SfxSlot* sl = usePreview ? &previewSlot : &sfxStore.slots[constrain(slotIdx, 0, 3)];
  if (!usePreview && sl->mode == 1 && loadWavSlotFS(slotIdx)) {
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcChangeFrequency(SPEAKER_PIN, 40000, 10);
    #else
      ledcChangeFrequency(2, 40000, 10);
    #endif
    pcmPos = 0; pcmPlaying = true; esp_timer_start_periodic(pcmTimer, 125);
  } else if (sl->count > 0) {
    activeIsPreview = usePreview; activeSlotIdx = usePreview ? 0 : constrain(slotIdx, 0, 3);
    sfxStep = 0; sfxStepStart = millis(); setSpeakerPWM(sl->steps[0].freq, sl->steps[0].duty);
  }
}

void playSound(int trackNum, bool isShortTick = false) {
  int idx = constrain(trackNum - 1, 0, 3);
  if (vibeAutoSync && !isMuted && masterVol > 0) {
    buildVibeFromAudioSlot(idx, vibePreview);
    triggerVibe(idx, true, trackNum, isShortTick);
  } else triggerVibe(idx, false, trackNum, isShortTick);
  triggerSfx(idx, false, trackNum, isShortTick);
}

void updateAudioAndVibe() {
  if (pcmTimer && !pcmPlaying && esp_timer_is_active(pcmTimer)) { esp_timer_stop(pcmTimer); setSpeakerPWM(0, 0); }
  if (activeSlotIdx >= 0) {
    const SfxSlot* sl = activeIsPreview ? &previewSlot : &sfxStore.slots[activeSlotIdx];
    if (millis() - sfxStepStart >= sl->steps[sfxStep].ms) {
      sfxStep++;
      if (sfxStep >= sl->count || sfxStep >= MAX_SFX_STEPS) { setSpeakerPWM(0, 0); activeSlotIdx = -1; }
      else { sfxStepStart = millis(); setSpeakerPWM(sl->steps[sfxStep].freq, sl->steps[sfxStep].duty); }
    }
  }
  if (activeVibeIdx >= 0) {
    const VibeSlot* vs = vibeIsPreview ? &vibePreview : &vibeStore.slots[activeVibeIdx];
    if (millis() - vibeStepStart >= vs->steps[vibeStep].ms) {
      vibeStep++;
      if (vibeStep >= vs->count || vibeStep >= MAX_VIBE_STEPS) { setVibePWM(0); activeVibeIdx = -1; }
      else { vibeStepStart = millis(); setVibePWM(vs->steps[vibeStep].pwr); }
    }
  }
}

// ================= 2D PIXEL ART CHARACTER ENGINE =================
uint16_t charKeyCol(char ch) {
  switch (ch) {
    case 'O': return 0xFD20; // Orange fur
    case 'D': return 0xB2A0; // Dark orange shade
    case 'W': return 0xFFFF; // White
    case 'P': return 0xFBB2; // Pink
    case 'E': return 0x18E3; // Dark charcoal eyes (non-zero so never transparent!)
    case 'C': return 0x07FF; // Cyan
    case 'Y': return 0xFFE0; // Gold
    case 'B': return 0x94B2; // Steel blue-gray
    case 'G': return 0x07E0; // Green
    default:  return 0x0000; // Transparent
  }
}

void decodeSprite24(uint16_t* dst, const char* rows[24]) {
  memset(dst, 0, 576 * sizeof(uint16_t));
  for (int r = 0; r < 24; r++) {
    const char* line = rows[r];
    for (int c = 0; c < 24 && line[c]; c++) dst[r * 24 + c] = charKeyCol(line[c]);
  }
}

void buildBuiltinCat(CharPack* p) {
  strcpy(p->name, "CAT PET"); p->fps = 4; p->partner = 21;
  static const char* idle0[24] = {
    "........................","........................",".....OO..........OO.....","....OPOO........OOPO....",
    "....OPPOOOOOOOOOOPPO....","....OOOOOOOOOOOOOOOO....","...OOOOOOOOOOOOOOOOOO...","...OOOOOOOOOOOOOOOOOO...",
    "...OOOEEOOOOOOOOEEOOO...","...OOOEEOOOOOOOOEEOOO...","...OOPOOWWWWWWWWOOPOO...","....OOOOOWWWPWWWOOOO....",
    ".....OOOOWWWWWWWOOO.....","......DDDDDDDDDDDD......","......CCCCCYYCCCCC......","......OOOOOWWOOOOO......",
    ".....OOOOOWWWWOOOOO..OO.",".....OOOOOWWWWOOOOO.OOD.",".....OOOOOWWWWOOOOOOOD..",".....DDDDDWWWWDDDDDDD...",
    "......WWW......WWW......","......WWW......WWW......","........................","........................"
  };
  static const char* idle1[24] = {
    "........................","........................","........................",".....OO..........OO.....",
    "....OPOO........OOPO....","....OPPOOOOOOOOOOPPO....","....OOOOOOOOOOOOOOOO....","...OOOOOOOOOOOOOOOOOO...",
    "...OOOOOOOOOOOOOOOOOO...","...OOOEEOOOOOOOOEEOOO...","...OOOEEOOOOOOOOEEOOO...","...OOPOOWWWWWWWWOOPOO...",
    "....OOOOOWWWPWWWOOOO....",".....OOOOWWWWWWWOOO.....","......DDDDDDDDDDDD......","......CCCCCYYCCCCC......",
    "......OOOOOWWOOOOO...OO.",".....OOOOOWWWWOOOOO.OOD.",".....OOOOOWWWWOOOOOOOD..",".....DDDDDWWWWDDDDDDD...",
    "......WWW......WWW......","......WWW......WWW......","........................","........................"
  };
  static const char* walk0[24] = {
    "........................","........................",".....OO..........OO.....","....OPOO........OOPO....",
    "....OPPOOOOOOOOOOPPO....","....OOOOOOOOOOOOOOOO....","...OOOOOOOOOOOOOOOOOO...","...OOOOOOOOOOOOOOOOOO...",
    "...OOOOEEOOOOOOOOEEOO...","...OOOOEEOOOOOOOOEEOO...","...OOOPOOWWWWWWWWOOPO...","....OOOOOWWWPWWWOOOO....",
    ".....OOOOWWWWWWWOOO.....","......DDDDDDDDDDDD......","..OO..CCCCCYYCCCCC......",".OOD..OOOOOWWOOOOO......",
    "..OOOOOOOOWWWWOOOOO.....","...DDDOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....",".....WWW..........WWW...",
    "....WWW............WWW..","........................","........................","........................"
  };
  static const char* walk1[24] = {
    "........................","........................","........................",".....OO..........OO.....",
    "....OPOO........OOPO....","....OPPOOOOOOOOOOPPO....","....OOOOOOOOOOOOOOOO....","...OOOOOOOOOOOOOOOOOO...",
    "...OOOOOOOOOOOOOOOOOO...","...OOOOEEOOOOOOOOEEOO...","...OOOOEEOOOOOOOOEEOO...","...OOOPOOWWWWWWWWOOPO...",
    "....OOOOOWWWPWWWOOOO....",".....OOOOWWWWWWWOOO.....",".OO...DDDDDDDDDDDD......",".OOD..CCCCCYYCCCCC......",
    "..OOOOOOOOWWWWOOOOO.....","...DDDOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....",".......WWW......WWW.....",
    ".......WWW......WWW.....","........................","........................","........................"
  };
  static const char* jump0[24] = {
    "..Y................C....",".....OO..........OO.....","....OPOO........OOPO....","....OPPOOOOOOOOOOPPO....",
    "...OOOOOOOOOOOOOOOOOO...","...OOOEEOOOOOOOOEEOOO...","...OOEOOEOOOOOOEOOEOO...","...OOPOOWWWWWWWWOOPOO...",
    "....OOOOOWWWPWWWOOOO....",".WW..OOOOWWWWWWWOOO..WW.",".WW...DDDDDDDDDDDD...WW.","..OOOOOCCCCYYCCCCOOOOO..",
    ".....OOOOOWWWWOOOOO.....",".....OOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....","......WWW......WWW......",
    ".....WWW........WWW.....","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* jump1[24] = {
    ".....C.............Y....",".....OO..........OO.....","....OPOO........OOPO....","....OPPOOOOOOOOOOPPO....",
    "...OOOOOOOOOOOOOOOOOO...","...OOEOOEOOOOOOEOOEOO...","...OOOEEOOOOOOOOEEOOO...","...OOPOOWWWWWWWWOOPOO...",
    ".WW.OOOOOWWWPWWWOOOO.WW.",".WW..OOOOWWWWWWWOOO..WW.","......DDDDDDDDDDDD......","...OOOOCCCCYYCCCCOOOO...",
    ".....OOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....","....WWW..........WWW....","...WWW............WWW...",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* fall0[24] = {
    "..........OO............","..........OOD...........",".....OO...OO.....OO.....","....OPOO..OO....OOPO....",
    "....OPPOOOOOOOOOOPPO....","...OOOOOOOOOOOOOOOOOO...","...OOOWEEOOOOOOEEWOOO...","...OOOWEEOOOOOOEEWOOO...",
    "....OOOPOWWWPWWWOOPO....","..WW..OOOOOOOOOOOO..WW..",".WW...CCCCCYYCCCCC...WW.","......OOOOOWWOOOOO......",
    ".....OOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....","....WWW..........WWW....","...WWW............WWW...",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* fall1[24] = {
    "...........OO...........","...........OOD..........","....OO.....OO.....OO....","...OPOO....OO....OOPO...",
    "....OPPOOOOOOOOOOPPO....","...OOOOOOOOOOOOOOOOOO...","...OOOWEEOOOOOOEEWOOO...","...OOOWEEOOOOOOEEWOOO...",
    "....OOOPOWWWPWWWOOPO....",".WW...OOOOOOOOOOOO...WW.",".WW...CCCCCYYCCCCC...WW.","......OOOOOWWOOOOO......",
    ".....OOOOOWWWWOOOOO.....",".....DDDDDWWWWDDDDD.....","...WWW............WWW...","....WWW..........WWW....",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* cling0[24] = {
    "........................","........................","..........OO......OO....",".........OPOO....OOPO...",
    ".........OPPOOOOOOPPO...","........OOOOOOOOOOOOOO..","........OOEEOOOOOEEOOO..","........OOEEOOOOOEEOOO..",
    "........OOPOWWWWWWPOWW..",".........OOOOOOOOOOOWW..",".........CCCCCYYCCCCCC..","........OOOOOOOOOOOOOO..",
    ".......OOOOOOOOOOOOOOOO.",".......OOOOOOOWWWWOOOO..","......OOD..OOOOOOWWW....",".....OOD...DDDDDDDD.....",
    "...........WWW..WWW.....","..........WWW....WWW....","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* cling1[24] = {
    "........................","........................","..........OO......OO....",".........OPOO....OOPO...",
    ".........OPPOOOOOOPPO...","........OOOOOOOOOOOOOO..","........OOEEOOOOOEEOOO..","........OOEEOOOOOEEOOO..",
    "........OOPOWWWWWWPOWW..",".........OOOOOOOOOOOWW..",".........CCCCCYYCCCCCC..","........OOOOOOOOOOOOOO..",
    ".......OOOOOOOOOOOOOOOO.",".......OOOOOOOWWWWOOOO..","....OOOD...OOOOOOWWW....","....OOD....DDDDDDDD.....",
    "..........WWW....WWW....","...........WWW..WWW.....","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* sleep0[24] = {
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    "........................","........................","..............CC........","................C.......",
    "........................",".......OO.......OO......","......OPOOOOOOOOOPO.....",".....OOOOOOOOOOOOOOO....",
    "....OOOOOOOOOOOOOOOOO...","....OOEEEOOOOOOOEEEOO...","....OOOPOWWWPWWWOOPOO...","....CCCCCYYYYCCCCCCCC...",
    "....OOOOOOOOOOWWWOOOO...",".....DDDDDDDDDDDDDDD....","........................","........................"
  };
  static const char* sleep1[24] = {
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    ".................CC.....","...................C....","........................","........................",
    "........................",".......OO.......OO......","......OPOOOOOOOOOPO.....",".....OOOOOOOOOOOOOOO....",
    "....OOOOOOOOOOOOOOOOO...","....OOEEEOOOOOOOEEEOO...","....OOOPOWWWPWWWOOPOO...","....CCCCCYYYYCCCCCCCC...",
    "....OOOOOOOOOOWWWOOOO...",".....DDDDDDDDDDDDDDD....","........................","........................"
  };
  decodeSprite24(p->frames[0][0], idle0);  decodeSprite24(p->frames[0][1], idle1);
  decodeSprite24(p->frames[1][0], walk0);  decodeSprite24(p->frames[1][1], walk1);
  decodeSprite24(p->frames[2][0], jump0);  decodeSprite24(p->frames[2][1], jump1);
  decodeSprite24(p->frames[3][0], fall0);  decodeSprite24(p->frames[3][1], fall1);
  decodeSprite24(p->frames[4][0], cling0); decodeSprite24(p->frames[4][1], cling1);
  decodeSprite24(p->frames[5][0], sleep0); decodeSprite24(p->frames[5][1], sleep1);
}

void buildBuiltinRobo(CharPack* p) {
  strcpy(p->name, "ROBO PET"); p->fps = 4; p->partner = 21;
  static const char* rIdle0[24] = {
    "...........YY...........","...........BB...........","...........BB...........","......BBBBBBBBBBBB......",
    ".....BBBBBBBBBBBBBB.....",".....BBEEEEEEEEEEBB.....",".....BBECCCCCCCCEBB.....",".....BBECCCCCCCCEBB.....",
    ".....BBEEEEEEEEEEBB.....","......BBBBBBBBBBBB......","........EEEEEEEE........",".....BBBBBBBBBBBBBB.....",
    "...BBBBBBBOOOOBBBBBBB...","...BB.BBBBBBBBBBBB.BB...","...BB.BBBBBBBBBBBB.BB...","...EE.BBBBBBBBBBBB.EE...",
    "......EEEEEEEEEEEE......",".......BBBB..BBBB.......",".......BBBB..BBBB.......","......EEEE....EEEE......",
    "........................","........................","........................","........................"
  };
  static const char* rIdle1[24] = {
    "...........CC...........","...........BB...........","...........BB...........","......BBBBBBBBBBBB......",
    ".....BBBBBBBBBBBBBB.....",".....BBEEEEEEEEEEBB.....",".....BBECCCCCCCCEBB.....",".....BBECCCCCCCCEBB.....",
    ".....BBEEEEEEEEEEBB.....","......BBBBBBBBBBBB......","........EEEEEEEE........",".....BBBBBBBBBBBBBB.....",
    "...BBBBBBBYYYYBBBBBBB...","...BB.BBBBBBBBBBBB.BB...","...BB.BBBBBBBBBBBB.BB...","...EE.BBBBBBBBBBBB.EE...",
    "......EEEEEEEEEEEE......",".......BBBB..BBBB.......",".......BBBB..BBBB.......","......EEEE....EEEE......",
    "........................","........................","........................","........................"
  };
  static const char* rJump0[24] = {
    "..C........YY........C..","...........BB...........","......BBBBBBBBBBBB......",".....BBEEEEEEEEEEBB.....",
    ".....BBEGGGGGGGGEBB.....",".....BBEGGGGGGGGEBB.....",".....BBEEEEEEEEEEBB.....","......BBBBBBBBBBBB......",
    "..EE....EEEEEEEE....EE..","..BB.BBBBBBBBBBBBBB.BB..","...BBBBBBBOOOOBBBBBBB...",".....BBBBBBBBBBBBBB.....",
    "......EEEEEEEEEEEE......","......BBBB....BBBB......",".....EEEE......EEEE.....","........................",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* rFall0[24] = {
    "...........OO...........","......BBBBBBBBBBBB......",".....BBEEEEEEEEEEBB.....",".....BBEWWWWWWWWEBB.....",
    ".....BBEOOOOOOOOEBB.....",".....BBEEEEEEEEEEBB.....","......BBBBBBBBBBBB......","..EE..BBBBBBBBBBBB..EE..",
    "..BB.BBBBBOOOOBBBBB.BB..",".....BBBBBBBBBBBBBB.....","......EEEEEEEEEEEE......",".....BBBB......BBBB.....",
    "....EEEE........EEEE....","........................","........................","........................",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* rSleep0[24] = {
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    "........................","........................","...........EE...........","......BBBBBBBBBBBB......",
    ".....BBBBBBBBBBBBBB.....",".....BBEEEEEEEEEEBB.....",".....BBEEEEEEEEEEBB.....",".....BBBBBBBBBBBBBB.....",
    "......EEEEEEEEEEEE......",".....BBBBBBBBBBBBBB.....",".....BBBBBBBBBBBBBB.....",".....EEEEEEEEEEEEEE.....",
    "........................","........................","........................","........................"
  };
  decodeSprite24(p->frames[0][0], rIdle0); decodeSprite24(p->frames[0][1], rIdle1);
  decodeSprite24(p->frames[1][0], rIdle0); decodeSprite24(p->frames[1][1], rIdle1);
  decodeSprite24(p->frames[2][0], rJump0); decodeSprite24(p->frames[2][1], rIdle1);
  decodeSprite24(p->frames[3][0], rFall0); decodeSprite24(p->frames[3][1], rIdle1);
  decodeSprite24(p->frames[4][0], rFall0); decodeSprite24(p->frames[4][1], rIdle0);
  decodeSprite24(p->frames[5][0], rSleep0);decodeSprite24(p->frames[5][1], rSleep0);
}

void buildBuiltinSlime(CharPack* p) {
  strcpy(p->name, "SLIME PET"); p->fps = 4; p->partner = 21;
  static const char* sIdle0[24] = {
    "........................","........................","........................","........................",
    "........................","........................","..........CCCC..........","........CCCCCCCC........",
    ".......CCCCCCCCCC.......","......CCWWCCCCCCCC......",".....CCWWCCCCCCCCCC.....",".....CCCCCCCCCCCCCC.....",
    "....CCCCEECCCCEECCCC....","....CCCCEECCCCEECCCC....","....CCPPCCCCCCCCPPCC....","....CCCCCCCCCCCCCCCC....",
    "....CCCCCCCCCCCCCCCC....",".....CCCCCCCCCCCCCC.....","......CCCCCCCCCCCC......","........................",
    "........................","........................","........................","........................"
  };
  static const char* sIdle1[24] = {
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    ".........CCCCCC.........",".......CCCCCCCCCC.......","......CCWWCCCCCCCC......",".....CCWWCCCCCCCCCC.....",
    "....CCCCCCCCCCCCCCCC....","...CCCCCEECCCCEECCCCC...","...CCCCCEECCCCEECCCCC...","...CCCPPCCCCCCCCPPPCC...",
    "...CCCCCCCCCCCCCCCCCC...","....CCCCCCCCCCCCCCCC....",".....CCCCCCCCCCCCCC.....","........................",
    "........................","........................","........................","........................"
  };
  static const char* sJump0[24] = {
    "..........CCCC..........","........CCCCCCCC........",".......CCWWCCCCCC.......","......CCWWCCCCCCCC......",
    "......CCEECCCCEECC......","......CCEECCCCEECC......",".....CCCCCCCCCCCCCC.....",".....CCCCCCCCCCCCCC.....",
    "......CCCCCCCCCCCC......",".......CCCCCCCCCC.......","........CCCCCCCC........","........................",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................"
  };
  static const char* sSleep0[24] = {
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    "........................","........................","........................","........................",
    ".......CCCCCCCCCC.......",".....CCCCCCCCCCCCCC.....","....CCCCCCCCCCCCCCCC....","...CCCCEECCCCCCEECCCC...",
    "...CCCCCCCCCCCCCCCCCC...","...CCCCCCCCCCCCCCCCCC...","....CCCCCCCCCCCCCCCC....","........................",
    "........................","........................","........................","........................"
  };
  decodeSprite24(p->frames[0][0], sIdle0);  decodeSprite24(p->frames[0][1], sIdle1);
  decodeSprite24(p->frames[1][0], sIdle0);  decodeSprite24(p->frames[1][1], sIdle1);
  decodeSprite24(p->frames[2][0], sJump0);  decodeSprite24(p->frames[2][1], sIdle1);
  decodeSprite24(p->frames[3][0], sJump0);  decodeSprite24(p->frames[3][1], sIdle0);
  decodeSprite24(p->frames[4][0], sIdle0);  decodeSprite24(p->frames[4][1], sIdle1);
  decodeSprite24(p->frames[5][0], sSleep0); decodeSprite24(p->frames[5][1], sSleep0);
}

String cpetFilePath(int i) { return "/cpet_" + String(i) + ".bin"; }

bool ensureCharLoaded(int pillId) {
  if (!activeCharPack) return false;
  if (loadedCharId == pillId) return true;
  if (pillId == 27) { buildBuiltinCat(activeCharPack); loadedCharId = 27; return true; }
  if (pillId == 28) { buildBuiltinRobo(activeCharPack); loadedCharId = 28; return true; }
  if (pillId == 29) { buildBuiltinSlime(activeCharPack); loadedCharId = 29; return true; }
  if (pillId >= 30 && pillId < 30 + MAX_CUSTOM_PETS) {
    File f = LittleFS.open(cpetFilePath(pillId - 30), "r");
    if (f && f.size() == sizeof(CharPack)) { f.read((uint8_t*)activeCharPack, sizeof(CharPack)); f.close(); loadedCharId = pillId; return true; }
    if (f) f.close();
  }
  buildBuiltinCat(activeCharPack); loadedCharId = pillId; return true;
}

void drawCharPass(UpperCanvas& uc) {
  if (petZone != 0) { uc.drawCircle(120, 120, 115, 0x18E3); return; }
  if (!activeCharPack) return;
  uint8_t stIdx = min((int)petState, CHAR_STATES - 1);
  uint8_t frIdx = petAnimF % CHAR_FRAMES;
  const uint16_t* fr = activeCharPack->frames[stIdx][frIdx];
  int ox = 120 + (int)roundf(petX) - 36;
  int py0 = 122 + (int)roundf(petY) - 36;

  for (int r = 0; r < 24; r++) {
    int sy = py0 + r * 3;
    if (sy + 3 <= uc.oy || sy >= uc.oy + 80) continue;
    for (int c = 0; c < 24; c++) {
      int sc = petFlipX ? (23 - c) : c;
      uint16_t col = fr[r * 24 + sc];
      if (col != 0) uc.fillRect(ox + c * 3, sy, 3, 3, col);
    }
  }
  if (petSleeping) {
    uc.setTextSize(1); uc.setTextColor(0x07FF);
    int zOff = ((millis() / 450) % 3) * 4;
    uc.setCursor(ox + 58, py0 + 8 - zOff); uc.print("Zzz");
  }
}

void updateCharPhysics() {
  uint8_t up = layout.upper[currentOri];
  uint8_t lp = layout.lower[currentOri];
  if (up < 27 || up > 32) return;
  unsigned long now = millis();
  if (now - lastPetFrameMs < 33) return;
  lastPetFrameMs = now;

  ensureCharLoaded(up);
  uint8_t fps = activeCharPack ? max(1, (int)activeCharPack->fps) : 4;
  if (now - lastPetAnimMs >= (unsigned long)(1000 / fps)) { lastPetAnimMs = now; petAnimF = (petAnimF + 1) % CHAR_FRAMES; }

  if (petHappyT > 0.0f) petHappyT = max(0.0f, petHappyT - 0.05f);
  bool canCross = (lp == 21);
  if (!canCross && petZone == 1) petZone = 0;

  if (petZone == 0) {
    if (petSleeping) { petState = 5; return; }
    float rad = currentTiltAngle * PI / 180.0f;
    bool tilted = (abs(currentTiltAngle) > 25);
    if (tilted) {
      petVx += sinf(rad) * 0.55f;
      petVy += cosf(rad) * 0.55f;
    } else {
      bool seekPortal = canCross && (now - petZoneEnteredMs > 10000);
      float targetX = seekPortal ? (currentOri == 1 ? 72.0f : (currentOri == 2 ? -72.0f : sinf(now * 0.0012f) * 28.0f)) : sinf(now * 0.0011f) * 32.0f;
      float targetY = seekPortal ? (currentOri == 0 ? 72.0f : 14.0f) : 18.0f;
      petVx += (targetX - petX) * 0.045f;
      petVy += (targetY - petY) * 0.045f;
    }
    petVx *= 0.88f; petVy *= 0.88f;
    petX += petVx; petY += petVy;

    if (fabsf(petVx) > 0.2f) petFlipX = (petVx < 0);

    bool hitPortal = canCross && (now - petZoneEnteredMs > 1500) && (
      (currentOri == 0 && petY > 56.0f) ||
      (currentOri == 1 && petX > 56.0f) ||
      (currentOri == 2 && petX < -56.0f)
    );
    if (hitPortal) {
      petZone = 1; petZoneEnteredMs = now;
      bool land = (currentOri != 0); int maxX = land ? 32 : 18, maxY = land ? 18 : 32;
      if (currentOri == 0) { lPetX = constrain(map((int)petX, -52, 52, 2, maxX - 3), 1, maxX - 2); lPetY = 0.0f; lPetVx = (random(0, 2) ? 0.55f : -0.55f); lPetVy = 1.6f; }
      else if (currentOri == 1) { lPetX = 0.0f; lPetY = maxY / 2.0f; lPetVx = 1.5f; lPetVy = 0.5f; }
      else { lPetX = maxX - 2.0f; lPetY = maxY / 2.0f; lPetVx = -1.5f; lPetVy = 0.5f; }
      playSound(4, true);
      return;
    }

    float dist = sqrtf(petX * petX + petY * petY);
    bool onWall = false;
    if (dist > 52.0f) {
      petX = (petX / dist) * 52.0f; petY = (petY / dist) * 52.0f;
      if (fabsf(petVx) + fabsf(petVy) > 2.2f) playSound(4, true);
      petVx *= -0.4f; petVy *= -0.4f;
      onWall = true;
    }

    if (petHappyT > 0.08f) petState = 2; // JUMP
    else if (tilted && onWall && abs(currentTiltAngle) > 35) { petState = 4; petFlipX = (petX < 0); } // CLING
    else if (tilted && (fabsf(petVx) + fabsf(petVy) > 0.6f)) petState = 3; // FALL
    else if (fabsf(petVx) > 0.35f) petState = 1; // WALK
    else petState = 0; // IDLE
  } else {
    bool land = (currentOri != 0); int maxX = land ? 32 : 18, maxY = land ? 18 : 32;
    if (!petSleeping) {
      lPetVy += 0.35f; if (abs(currentTiltAngle) > 25) lPetVx += sinf(currentTiltAngle * PI / 180.0f) * 0.25f;
      lPetX += lPetVx; lPetY += lPetVy;
      if (lPetX < 1.0f) { lPetX = 1.0f; lPetVx = fabsf(lPetVx) * 0.85f; if (lPetVx < 0.35f) lPetVx = 0.45f; }
      if (lPetX > maxX - 2) { lPetX = maxX - 2.0f; lPetVx = -fabsf(lPetVx) * 0.85f; if (fabsf(lPetVx) < 0.35f) lPetVx = -0.45f; }
      if (lPetY >= maxY - 2) { lPetY = maxY - 2.0f; lPetVy = ((random(0, 100) < 6) ? -2.2f : 0.0f); }
      if (lPetY < 0.0f) lPetY = 0.0f;
      if (now - petZoneEnteredMs > 9000) {
        petZone = 0; petZoneEnteredMs = now;
        petX = (currentOri == 1) ? 46.0f : (currentOri == 2 ? -46.0f : 0.0f);
        petY = (currentOri == 0) ? 46.0f : 8.0f;
        petVx = (currentOri == 1) ? -2.5f : (currentOri == 2 ? 2.5f : 0.0f);
        petVy = (currentOri == 0) ? -3.2f : -1.5f;
        petHappyT = 0.6f;
        playSound(4, true);
      }
    }
  }
}

// ================= HELPERS & FS =================
void resetCustomRuntime(int i) { if (i >= 0 && i < MAX_CUSTOM_APPS) { custRun[i] = false; custVal[i] = (store.apps[i].type == 0) ? store.apps[i].target * 60 : 0; } }

void parseScriptMeta(const char* src, char* outName, uint8_t* outPartner, int* outVal, bool* outRun) {
  if (outRun) *outRun = false; if (outVal) *outVal = 1; if (outPartner) *outPartner = 255; strcpy(outName, "CODE PILL");
  String s = String(src); int pos = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (line.startsWith("@name ")) line.substring(6).toCharArray(outName, 13);
    else if (outPartner && line.startsWith("@pair ")) *outPartner = constrain(line.substring(6).toInt(), 0, 255);
    else if (outVal && line.startsWith("@wheel VAL ")) { int sp = line.indexOf(' ', 11); if (sp > 11) *outVal = line.substring(11, sp).toInt(); }
    else if (outVal && line.startsWith("@wheel MIN ")) { int sp = line.indexOf(' ', 11); if (sp > 11) *outVal = line.substring(11, sp).toInt() * 60; }
  }
}

String animFilePath(int i)            { return "/anim_" + String(i) + ".bin"; }
String photoFilePath(char scr, int i) { return (scr == 'u' ? "/photo_" : "/lphoto_") + String(i) + ".jpg"; }
String scriptPath(char scr, int i)    { return (scr == 'u' ? "/uscript_" : "/lscript_") + String(i) + ".txt"; }
void saveAppsFS()     { File f = LittleFS.open("/apps.dat", "w");      if (f) { f.write((uint8_t*)&store, sizeof(store)); f.close(); } }
void saveLayoutFS()   { File f = LittleFS.open("/layout.dat", "w");    if (f) { f.write((uint8_t*)&layout, sizeof(layout)); f.close(); } }
void saveAnimIdxFS()  { File f = LittleFS.open("/anim_idx3.dat", "w"); if (f) { f.write((uint8_t*)&animIdx, sizeof(animIdx)); f.close(); } }
void savePhotoIdxFS(char scr) { File f = LittleFS.open(scr == 'u' ? "/photo_idx.dat" : "/lphoto_idx.dat", "w"); if (f) { f.write((uint8_t*)(scr == 'u' ? &photoIdx : &lPhotoIdx), sizeof(PhotoIndex)); f.close(); } }
void savePetIdxFS()   { File f = LittleFS.open("/cpet_idx.dat", "w");  if (f) { f.write((uint8_t*)&petIdx, sizeof(petIdx)); f.close(); } }
void saveCodeMetaFS(char scr) { File f = LittleFS.open(scr == 'u' ? "/ucode_idx2.dat" : "/lcode_idx2.dat", "w"); if (f) { f.write((uint8_t*)(scr == 'u' ? &uCodeMeta : &lCodeMeta), sizeof(CodeMeta)); f.close(); } }
void saveScriptFS(char scr, int i) { File f = LittleFS.open(scriptPath(scr, i), "w"); if (f) { f.print(scr == 'u' ? uScripts[i] : lScripts[i]); f.close(); } }

void saveAnimSlotFS(int idx, const uint16_t* src) {
  if (!src || idx < 0 || idx >= MAX_SAVED_ANIMS) return;
  File f = LittleFS.open(animFilePath(idx), "w");
  if (f) { f.write((const uint8_t*)src, MAX_ANIM_FRAMES * 576 * sizeof(uint16_t)); f.close(); }
}

bool loadAnimSlotInto(int idx, uint16_t* dst, int& loadedSlotRef) {
  if (!dst || idx < 0 || idx >= animIdx.count) return false;
  if (loadedSlotRef == idx) return true;
  File f = LittleFS.open(animFilePath(idx), "r");
  size_t expect = MAX_ANIM_FRAMES * 576 * sizeof(uint16_t);
  if (f && f.size() == expect) { f.read((uint8_t*)dst, expect); f.close(); loadedSlotRef = idx; return true; }
  if (f) f.close();
  return false;
}

uint8_t* loadFileBytes(const char* path, size_t* outLen) {
  *outLen = 0; File f = LittleFS.open(path, "r");
  if (!f || f.size() == 0 || f.size() > 40960) { if (f) f.close(); return nullptr; }
  size_t sz = f.size(); uint8_t* buf = (uint8_t*)malloc(sz);
  if (!buf) { f.close(); return nullptr; }
  f.read(buf, sz); f.close(); *outLen = sz; return buf;
}

void seedPhotoDefaults() {
  photoIdx.magic = 0xB4; memset(photoIdx.items, 0, sizeof(photoIdx.items));
  lPhotoIdx.magic = 0xB5; memset(lPhotoIdx.items, 0, sizeof(lPhotoIdx.items));
  for (int i = 0; i < MAX_PHOTOS; i++) { photoIdx.items[i].partner = 255; lPhotoIdx.items[i].partner = 255; }
  savePhotoIdxFS('u'); savePhotoIdxFS('l');
}

void seedPetDefaults() {
  petIdx.magic = 0xD8;
  memset(petIdx.items, 0, sizeof(petIdx.items));
  for (int i = 0; i < MAX_CUSTOM_PETS; i++) petIdx.items[i].partner = 21;
  savePetIdxFS();
}

void seedCodeDefaults() {
  uCodeMeta.magic = 0xE3; uCodeMeta.count = 2; lCodeMeta.magic = 0xE3; lCodeMeta.count = 1;
  memset(uScripts, 0, sizeof(uScripts)); memset(lScripts, 0, sizeof(lScripts));
  const char* uDaytona = "@name DAYTONA\n@pair 0\nTICKS 120 120 112 118 60 #a1a1aa\nCAPSULES 120 120 102 #ffffff\nCROWN 120 26 #ffffff\nTEXT 120 40 1 #ffffff \"ROLEX\"\nTEXT 120 50 1 #9ca3af \"OYSTER PERPETUAL\"\nSUBDIAL 68 108 32 #ffffff\nBOLT 68 122 #ffffff\nTEXT 68 95 1 #ffffff \"{BRIGHT}\"\nSUBDIAL 172 108 32 #ffffff\nTEXT 172 93 1 #ffffff \"1000\"\nLINE 156 105 188 105 #ffffff\nTEXT 172 109 1 #ffffff \"62\"\nHEART 172 124 #ffffff\nTEXT 120 129 1 #ef4444 \"DAYTONA\"\nDAYDIAL 120 168 32 #ffffff\nDATEBOX 164 156 24 18 #ffffff\nTHICKHAND HH 52 5 #d4d4d8\nTHICKHAND MM 84 4 #ffffff\nHAND SS 96 #ef4444\n";
  strncpy(uScripts[0], uDaytona, MAX_CODE_LEN - 1); parseScriptMeta(uScripts[0], uCodeMeta.names[0], &uCodeMeta.partners[0], &uCodeVal[0], &uCodeRun[0]);
  const char* uDice = "@name DICE ROLL\n@wheel VAL 1 6\n@click RANDOM 1 6\n@ring VAL 6 #f59e0b\nTEXT 120 48 2 #f59e0b \"DICE\"\nRECT 84 82 72 72 #ffffff\nTEXT 120 100 5 #06b6d4 \"{VAL}\"\nTEXT 120 172 1 #9ca3af \"CLICK TO ROLL\"\n";
  strncpy(uScripts[1], uDice, MAX_CODE_LEN - 1); parseScriptMeta(uScripts[1], uCodeMeta.names[1], &uCodeMeta.partners[1], &uCodeVal[1], &uCodeRun[1]);
  const char* lCode = "@name NEON TIME\nFILL #050510\nDIGITS 3 3 TIME #06b6d4\nBAR SS 60 #ec4899\n";
  strncpy(lScripts[0], lCode, MAX_CODE_LEN - 1); parseScriptMeta(lScripts[0], lCodeMeta.names[0], &lCodeMeta.partners[0], nullptr, nullptr);
  saveCodeMetaFS('u'); saveScriptFS('u', 0); saveScriptFS('u', 1); saveCodeMetaFS('l'); saveScriptFS('l', 0);
}

void seedDefaults() {
  store.magic = 0xA6; store.count = 2;
  strcpy(store.apps[0].name, "STUDY GOAL"); store.apps[0].type = 1; store.apps[0].target = 6; store.apps[0].colorIdx = 5;
  strcpy(store.apps[1].name, "TEA 4M");     store.apps[1].type = 0; store.apps[1].target = 4; store.apps[1].colorIdx = 2;
  layout.magic = 0xBA; layout.upper[0] = 14; layout.lower[0] = 0; layout.upper[1] = 3; layout.lower[1] = 1; layout.upper[2] = 5; layout.lower[2] = 2;
  animIdx.magic = 0xD3; animIdx.count = 2;
  strcpy(animIdx.items[0].name, "COFFEE"); animIdx.items[0].target = 0; animIdx.items[0].len = 4; animIdx.items[0].fps = 4; animIdx.items[0].partner = 255;
  strcpy(animIdx.items[1].name, "SMILEY"); animIdx.items[1].target = 1; animIdx.items[1].len = 2; animIdx.items[1].fps = 2; animIdx.items[1].partner = 255;
  saveAppsFS(); saveLayoutFS(); saveAnimIdxFS();
  if (animBufU) {
    memset(animBufU, 0, MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
    const char* cup[8] = {"00202000","00020200","01111100","01222110","01222101","01111110","00111100","02222220"};
    for (int f = 0; f < 4; f++) for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) { uint8_t px = cup[r][c] - '0'; int sh = (r < 2 && (f % 2 == 1)) ? 1 : 0; if (px) animBufU[f * 576 + (12 + r) * 18 + (5 + c + sh)] = PIX_PALETTE[px]; }
    saveAnimSlotFS(0, animBufU);
    memset(animBufU, 0, MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
    for (int f = 0; f < 2; f++) {
      for (int y = 4; y < 20; y++) for (int x = 4; x < 20; x++) { int d = (x - 12) * (x - 12) + (y - 12) * (y - 12); if (d >= 48 && d <= 64) animBufU[f * 576 + y * 24 + x] = 0xFD20; }
      if (f == 0) { animBufU[f*576+9*24+9] = 0x07FF; animBufU[f*576+10*24+9] = 0x07FF; animBufU[f*576+9*24+14] = 0x07FF; animBufU[f*576+10*24+14] = 0x07FF; }
      else        { animBufU[f*576+10*24+8] = 0x07FF; animBufU[f*576+10*24+9] = 0x07FF; animBufU[f*576+10*24+14] = 0x07FF; animBufU[f*576+10*24+15] = 0x07FF; }
      for (int x = 9; x <= 14; x++) animBufU[f * 576 + ((x == 9 || x == 14) ? 14 : 15) * 24 + x] = 0xFFFF;
    }
    saveAnimSlotFS(1, animBufU); loadedAnimSlotU = -1; loadAnimSlotInto(0, animBufU, loadedAnimSlotU);
  }
  seedPhotoDefaults(); seedPetDefaults(); seedCodeDefaults(); seedDefaultSfx(); seedDefaultVibe(); seedDefaultCal();
}

void loadFromFS() {
  bool okA=false, okL=false, okI=false, okCU=false, okCL=false, okS=false, okV=false, okC=false, okP=false, okLP=false, okPT=false;
  if (LittleFS.exists("/apps.dat"))       { File f = LittleFS.open("/apps.dat", "r");       if (f && f.size() == sizeof(store))     { f.read((uint8_t*)&store, sizeof(store)); okA = (store.magic == 0xA6); } if (f) f.close(); }
  if (LittleFS.exists("/layout.dat"))     { File f = LittleFS.open("/layout.dat", "r");     if (f && f.size() == sizeof(layout))    { f.read((uint8_t*)&layout, sizeof(layout)); okL = (layout.magic == 0xBA); } if (f) f.close(); }
  if (LittleFS.exists("/anim_idx3.dat"))  { File f = LittleFS.open("/anim_idx3.dat", "r");  if (f && f.size() == sizeof(animIdx))   { f.read((uint8_t*)&animIdx, sizeof(animIdx)); okI = (animIdx.magic == 0xD3); } if (f) f.close(); }
  if (LittleFS.exists("/ucode_idx2.dat")) { File f = LittleFS.open("/ucode_idx2.dat", "r"); if (f && f.size() == sizeof(uCodeMeta)) { f.read((uint8_t*)&uCodeMeta, sizeof(uCodeMeta)); okCU = (uCodeMeta.magic == 0xE3); } if (f) f.close(); }
  if (LittleFS.exists("/lcode_idx2.dat")) { File f = LittleFS.open("/lcode_idx2.dat", "r"); if (f && f.size() == sizeof(lCodeMeta)) { f.read((uint8_t*)&lCodeMeta, sizeof(lCodeMeta)); okCL = (lCodeMeta.magic == 0xE3); } if (f) f.close(); }
  if (LittleFS.exists("/sfx2.dat"))       { File f = LittleFS.open("/sfx2.dat", "r");       if (f && f.size() == sizeof(sfxStore))  { f.read((uint8_t*)&sfxStore, sizeof(sfxStore)); okS = (sfxStore.magic == 0xF2); } if (f) f.close(); }
  if (LittleFS.exists("/vibe2.dat"))      { File f = LittleFS.open("/vibe2.dat", "r");      if (f && f.size() == sizeof(vibeStore)) { f.read((uint8_t*)&vibeStore, sizeof(vibeStore)); okV = (vibeStore.magic == 0x72); } if (f) f.close(); }
  if (LittleFS.exists("/cal4.dat"))       { File f = LittleFS.open("/cal4.dat", "r");       if (f && f.size() == sizeof(calStore))  { f.read((uint8_t*)&calStore, sizeof(calStore)); okC = (calStore.magic == 0xC4); } if (f) f.close(); }
  if (LittleFS.exists("/photo_idx.dat"))  { File f = LittleFS.open("/photo_idx.dat", "r");  if (f && f.size() == sizeof(photoIdx))  { f.read((uint8_t*)&photoIdx, sizeof(photoIdx)); okP = (photoIdx.magic == 0xB4); } if (f) f.close(); }
  if (LittleFS.exists("/lphoto_idx.dat")) { File f = LittleFS.open("/lphoto_idx.dat", "r"); if (f && f.size() == sizeof(lPhotoIdx)) { f.read((uint8_t*)&lPhotoIdx, sizeof(lPhotoIdx)); okLP = (lPhotoIdx.magic == 0xB5); } if (f) f.close(); }
  if (LittleFS.exists("/cpet_idx.dat"))   { File f = LittleFS.open("/cpet_idx.dat", "r");   if (f && f.size() == sizeof(petIdx))    { f.read((uint8_t*)&petIdx, sizeof(petIdx)); okPT = (petIdx.magic == 0xD8); } if (f) f.close(); }

  if (!okA || !okL || !okI) seedDefaults();
  else {
    loadAnimSlotInto(0, animBufU, loadedAnimSlotU);
    if (!okCU || !okCL) seedCodeDefaults();
    else {
      for (int i = 0; i < uCodeMeta.count && i < MAX_CODE_PILLS; i++) { File f = LittleFS.open(scriptPath('u', i), "r"); if (f) { size_t n = f.readBytes(uScripts[i], MAX_CODE_LEN - 1); uScripts[i][n] = 0; f.close(); parseScriptMeta(uScripts[i], uCodeMeta.names[i], &uCodeMeta.partners[i], &uCodeVal[i], &uCodeRun[i]); } }
      for (int i = 0; i < lCodeMeta.count && i < MAX_CODE_PILLS; i++) { File f = LittleFS.open(scriptPath('l', i), "r"); if (f) { size_t n = f.readBytes(lScripts[i], MAX_CODE_LEN - 1); lScripts[i][n] = 0; f.close(); parseScriptMeta(lScripts[i], lCodeMeta.names[i], &lCodeMeta.partners[i], nullptr, nullptr); } }
    }
    if (!okS) seedDefaultSfx();
    if (!okV) seedDefaultVibe();
    else { vibeEnabled = vibeStore.enabled != 0; masterVibe = constrain((int)vibeStore.strength, 0, 100); vibeAutoSync = vibeStore.autoSync != 0; }
    if (!okC) seedDefaultCal();
    if (!okP) { photoIdx.magic = 0xB4; memset(photoIdx.items, 0, sizeof(photoIdx.items)); for(int i=0;i<MAX_PHOTOS;i++)photoIdx.items[i].partner=255; savePhotoIdxFS('u'); }
    if (!okLP){ lPhotoIdx.magic = 0xB5; memset(lPhotoIdx.items, 0, sizeof(lPhotoIdx.items)); for(int i=0;i<MAX_PHOTOS;i++)lPhotoIdx.items[i].partner=255; savePhotoIdxFS('l'); }
    if (!okPT) seedPetDefaults();
  }
  rebuildCalLut(0); rebuildCalLut(1); loadVolFS(); loadNameFS();
  for (int i = 0; i < MAX_CUSTOM_APPS; i++) resetCustomRuntime(i);
}

void setOrientation(int ori) {
  if (ori < 0 || ori > 2) return;
  currentOri = ori;
  int r1 = (currentOri == 0 ? 2 : (currentOri == 1 ? 3 : 1));
  tft.setRotation((r1 + TFT1_ROT_OFFSET) % 4);
  int r2 = (currentOri == 0 ? 0 : (currentOri == 1 ? 1 : 3));
  tft2.setRotation((r2 + TFT2_ROT_OFFSET) % 4);
  if (lowerBuf) {
    spr2.setColorDepth(16);
    spr2.setBuffer(lowerBuf, tft2.width(), tft2.height() / 2, 16);
    spr2.fillScreen(0xF800);
    spr2BigEndian = (lowerBuf[0] == 0x00F8);
  }
  if (layout.upper[currentOri] >= 18 && layout.upper[currentOri] < 24) loadAnimSlotInto(layout.upper[currentOri] - 18, animBufU, loadedAnimSlotU);
  if (layout.lower[currentOri] >= 8 && layout.lower[currentOri] < 14) loadAnimSlotInto(layout.lower[currentOri] - 8, animBufL, loadedAnimSlotL);
  if (layout.upper[currentOri] >= 27 && layout.upper[currentOri] <= 32) ensureCharLoaded(layout.upper[currentOri]);
  needsFullRedraw = true; lowerNeedsFullRedraw = true;
}

uint8_t activeUpperPill() { return layout.upper[currentOri]; }
uint8_t activeLowerPill() { return layout.lower[currentOri]; }

// ================= SMARTSCRIPT V2 =================
uint16_t parseHex565(String hx) { hx.trim(); if (hx.startsWith("#")) hx = hx.substring(1); uint32_t v = strtoul(hx.c_str(), NULL, 16); return lgfx::color565((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF); }

void drawThickHand(UpperCanvas& uc, int cx, int cy, float deg, int len, float w, uint16_t col) {
  float rad = (deg - 90.0f) * PI / 180.0f; int x2 = cx + cos(rad) * len, y2 = cy + sin(rad) * len;
  uc.drawWideLine(cx, cy, x2, y2, w, col); uc.drawLine(cx, cy, x2, y2, ST77XX_WHITE); uc.fillSmoothCircle(cx, cy, 5, col);
}

void handleCodePillInput(int idx, int kind, int dir) {
  if (idx < 0 || idx >= uCodeMeta.count) return;
  String s = String(uScripts[idx]); int pos = 0; bool handled = false;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (kind == 0 && line.startsWith("@wheel ")) {
      String r = line.substring(7);
      if (r.startsWith("VAL ")) { int sp = r.indexOf(' ', 4); uCodeVal[idx] = constrain(uCodeVal[idx] + dir, r.substring(4, sp).toInt(), r.substring(sp + 1).toInt()); handled = true; needsPartialRedraw = true; }
      else if (r.startsWith("MIN ") && !uCodeRun[idx]) { int sp = r.indexOf(' ', 4); uCodeVal[idx] = constrain((uCodeVal[idx] / 60) + dir, r.substring(4, sp).toInt(), r.substring(sp + 1).toInt()) * 60; handled = true; needsPartialRedraw = true; }
    } else if (kind == 1 && line.startsWith("@click ")) {
      String r = line.substring(7);
      if (r == "TOGGLE") { uCodeRun[idx] = !uCodeRun[idx]; handled = true; needsPartialRedraw = true; }
      else if (r.startsWith("INC ")) { int sp = r.indexOf(' ', 4), mn = r.substring(4, sp).toInt(), mx = r.substring(sp + 1).toInt(); uCodeVal[idx] = (uCodeVal[idx] < mx) ? uCodeVal[idx] + 1 : mn; handled = true; needsPartialRedraw = true; }
      else if (r.startsWith("RANDOM ")) { int sp = r.indexOf(' ', 7); uCodeVal[idx] = random(r.substring(7, sp).toInt(), r.substring(sp + 1).toInt() + 1); handled = true; needsPartialRedraw = true; }
    }
  }
  if (kind == 0 && !handled) { themeIdx = (themeIdx + dir + 5) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  if (kind == 2) { parseScriptMeta(uScripts[idx], uCodeMeta.names[idx], &uCodeMeta.partners[idx], &uCodeVal[idx], &uCodeRun[idx]); needsFullRedraw = true; }
}

void tickCodePills() {
  for (int idx = 0; idx < uCodeMeta.count; idx++) {
    if (!uCodeRun[idx]) continue;
    String s = String(uScripts[idx]); int pos = 0;
    while (pos < (int)s.length()) {
      int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
      if (line.startsWith("@tick TIMER")) { int snd = line.length() > 12 ? line.substring(12).toInt() : 3; if (uCodeVal[idx] > 0) { uCodeVal[idx]--; if (activeUpperPill() == 14 + idx) needsPartialRedraw = true; if (uCodeVal[idx] == 0) { uCodeRun[idx] = false; if (snd > 0) playSound(snd); } } }
      else if (line.startsWith("@tick COUNTUP")) { uCodeVal[idx]++; if (activeUpperPill() == 14 + idx) needsPartialRedraw = true; }
    }
  }
}

void drawProgressDots(UpperCanvas& uc, float progress, uint16_t activeColor) {
  int totalDots = 36, activeDots = round(progress * totalDots);
  for (int i = 0; i < totalDots; i++) { float a = (i * 10.0f - 90.0f) * PI / 180.0f; uc.fillSmoothCircle(120 + cos(a) * 102, 120 + sin(a) * 102, 3, (i < activeDots) ? activeColor : 0x2104); }
}

void drawCodePill(UpperCanvas& uc, int idx) {
  if (idx < 0 || idx >= uCodeMeta.count) return;
  String s = String(uScripts[idx]); uint16_t ringCol = ACCENT_COLORS[themeIdx]; float ringProg = clockSec / 60.0f; bool hasRing = false;
  int pos = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (line.startsWith("@ring ")) { hasRing = true; int sp1 = line.indexOf(' ', 6), sp2 = line.indexOf(' ', sp1 + 1); if (sp1 > 6 && sp2 > sp1) { String src = line.substring(6, sp1); float mx = max(1.0f, line.substring(sp1 + 1, sp2).toFloat()); ringCol = parseHex565(line.substring(sp2 + 1)); ringProg = (src == "SS") ? clockSec / mx : (src == "VAL" ? uCodeVal[idx] / mx : uCodeVal[idx] / (mx * 60.0f)); } }
  }
  if (hasRing) { uc.fillArc(120, 120, 117, 119, 0, 360, 0x3186); uc.fillArc(120, 120, 114, 116, 0, 360, ringCol); drawProgressDots(uc, constrain(ringProg, 0.0f, 1.0f), ringCol); }

  pos = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (line.length() == 0 || line.startsWith("@") || line.startsWith("#")) continue;
    if (line.startsWith("TEXT ")) {
      int q1 = line.indexOf('"'), q2 = line.lastIndexOf('"');
      if (q1 > 5 && q2 > q1) {
        String hdr = line.substring(5, q1); hdr.trim(); String msg = line.substring(q1 + 1, q2);
        int s1 = hdr.indexOf(' '), s2 = hdr.indexOf(' ', s1 + 1), s3 = hdr.indexOf(' ', s2 + 1);
        if (s1 > 0 && s2 > s1 && s3 > s2) {
          int x = hdr.substring(0, s1).toInt(), y = hdr.substring(s1 + 1, s2).toInt(), sz = constrain(hdr.substring(s2 + 1, s3).toInt(), 1, 6);
          uint16_t col = parseHex565(hdr.substring(s3 + 1));
          char b2[6], bmm[8]; sprintf(b2, "%02d", clockHour); msg.replace("{HH}", b2); sprintf(b2, "%02d", clockMin); msg.replace("{MM}", b2); sprintf(b2, "%02d", clockSec); msg.replace("{SS}", b2);
          sprintf(b2, "%02d", clockDate); msg.replace("{DATE}", b2); const char* days[] = {"SUN","MON","TUE","WED","THU","FRI","SAT"}; msg.replace("{DOW}", days[clockDow % 7]);
          msg.replace("{VAL}", String(uCodeVal[idx])); sprintf(bmm, "%02d:%02d", uCodeVal[idx] / 60, uCodeVal[idx] % 60); msg.replace("{MMSS}", bmm);
          msg.replace("{STATE}", uCodeRun[idx] ? "RUNNING" : "PAUSED"); msg.replace("{BRIGHT}", String(map(currentBrightness, 0, 255, 0, 100)));
          uc.setTextSize(sz); uc.setTextColor(col); uc.setCursor(x - (msg.length() * 3 * sz), y); uc.print(msg);
        }
      }
    } else if (line.startsWith("HAND ")) {
      int s1 = line.indexOf(' ', 5), s2 = line.indexOf(' ', s1 + 1);
      if (s1 > 5 && s2 > s1) { String tp = line.substring(5, s1); int len = line.substring(s1 + 1, s2).toInt(); uint16_t col = parseHex565(line.substring(s2 + 1)); float deg = (tp == "HH") ? ((clockHour % 12) + clockMin / 60.0f) * 30.0f : (tp == "MM" ? (clockMin + clockSec / 60.0f) * 6.0f : (tp == "SS" ? clockSec * 6.0f : (uCodeVal[idx] % 60) * 6.0f)); float rad = (deg - 90.0f) * PI / 180.0f; uc.drawWideLine(120, 120, 120 + cos(rad) * len, 120 + sin(rad) * len, 2.0f, col); uc.fillSmoothCircle(120, 120, 4, col); }
    } else if (line.startsWith("THICKHAND ")) {
      int s1 = line.indexOf(' ', 10), s2 = line.indexOf(' ', s1 + 1), s3 = line.indexOf(' ', s2 + 1);
      if (s1 > 10 && s2 > s1 && s3 > s2) { String tp = line.substring(10, s1); int len = line.substring(s1 + 1, s2).toInt(), w = line.substring(s2 + 1, s3).toInt(); drawThickHand(uc, 120, 120, (tp == "HH") ? ((clockHour % 12) + clockMin / 60.0f) * 30.0f : ((clockMin + clockSec / 60.0f) * 6.0f), len, (float)w, parseHex565(line.substring(s3 + 1))); }
    } else {
      int nums[6], nCnt = 0; String colStr = "#ffffff"; int sp = line.indexOf(' '); String cmd = line.substring(0, sp), args = line.substring(sp + 1); int cur = 0;
      while (cur < (int)args.length() && nCnt < 6) { int nx = args.indexOf(' ', cur); if (nx < 0) nx = args.length(); String tok = args.substring(cur, nx); tok.trim(); if (tok.startsWith("#")) { colStr = tok; break; } else if (tok.length() > 0) nums[nCnt++] = tok.toInt(); cur = nx + 1; }
      uint16_t col = parseHex565(colStr);
      if (cmd == "CIRCLE" && nCnt >= 3) uc.drawCircle(nums[0], nums[1], nums[2], col);
      else if (cmd == "FILLCIRCLE" && nCnt >= 3) uc.fillSmoothCircle(nums[0], nums[1], nums[2], col);
      else if (cmd == "RECT" && nCnt >= 4) uc.drawRect(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "FILLRECT" && nCnt >= 4) uc.fillRect(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "LINE" && nCnt >= 4) uc.drawLine(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "TICKS" && nCnt >= 5) { for (int i = 0; i < nums[4]; i++) { float a = (i * (360.0f / nums[4]) - 90.0f) * PI / 180.0f; int r1 = (i % 5 == 0) ? nums[2] - 2 : nums[2]; uc.drawLine(nums[0] + cos(a) * r1, nums[1] + sin(a) * r1, nums[0] + cos(a) * nums[3], nums[1] + sin(a) * nums[3], (i % 5 == 0) ? ST77XX_WHITE : col); } }
      else if (cmd == "CAPSULES" && nCnt >= 3) { for (int h = 1; h < 12; h++) { float a = (h * 30.0f - 90.0f) * PI / 180.0f; uc.fillSmoothCircle(nums[0] + cos(a) * nums[2], nums[1] + sin(a) * nums[2], 4, col); } }
      else if (cmd == "CROWN" && nCnt >= 2) { int cx = nums[0], cy = nums[1]; uc.fillTriangle(cx-8, cy+6, cx-10, cy-4, cx-3, cy+4, col); uc.fillTriangle(cx-4, cy+6, cx, cy-7, cx+4, cy+6, col); uc.fillTriangle(cx+3, cy+4, cx+10, cy-4, cx+8, cy+6, col); uc.fillRect(cx-7, cy+5, 14, 3, col); }
      else if (cmd == "SUBDIAL" && nCnt >= 3) { int cx = nums[0], cy = nums[1], r = nums[2]; uc.drawCircle(cx, cy, r, col); uc.drawCircle(cx, cy, r - 7, 0x7BEF); for (int k = 0; k < 8; k++) { float a = (k * 45.0f - 90.0f) * PI / 180.0f; uc.drawLine(cx + cos(a) * (r - 7), cy + sin(a) * (r - 7), cx + cos(a) * r, cy + sin(a) * r, 0x7BEF); } }
      else if (cmd == "DAYDIAL" && nCnt >= 3) { int cx = nums[0], cy = nums[1], r = nums[2]; uc.drawCircle(cx, cy, r, col); uc.drawCircle(cx, cy, r - 9, 0x7BEF); for (int d = 0; d < 7; d++) { float a = (d * (360.0f / 7.0f) - 90.0f) * PI / 180.0f; uc.drawLine(cx + cos(a) * (r - 9), cy + sin(a) * (r - 9), cx + cos(a) * r, cy + sin(a) * r, 0x7BEF); } float da = (clockDow * (360.0f / 7.0f) - 90.0f) * PI / 180.0f; uc.drawWideLine(cx, cy, cx + cos(da) * (r - 11), cy + sin(da) * (r - 11), 2.0f, 0xF800); uc.fillSmoothCircle(cx, cy, 3, col); }
      else if (cmd == "DATEBOX" && nCnt >= 4) { uc.fillRoundRect(nums[0], nums[1], nums[2], nums[3], 3, ST77XX_BLACK); uc.drawRoundRect(nums[0], nums[1], nums[2], nums[3], 3, col); char db[4]; sprintf(db, "%02d", clockDate); uc.setTextSize(1); uc.setTextColor(col); uc.setCursor(nums[0] + 7, nums[1] + 5); uc.print(db); }
      else if (cmd == "BOLT" && nCnt >= 2) { int bx = nums[0], by = nums[1]; uc.drawLine(bx+1, by-4, bx-2, by, col); uc.drawLine(bx-2, by, bx+2, by, col); uc.drawLine(bx+2, by, bx-1, by+4, col); }
      else if (cmd == "HEART" && nCnt >= 2) { int hx = nums[0], hy = nums[1]; uc.fillCircle(hx-2, hy-1, 2, col); uc.fillCircle(hx+2, hy-1, 2, col); uc.fillTriangle(hx-4, hy, hx+4, hy, hx, hy+4, col); }
    }
  }
}

// ================= INPUT =================
void wheelTurn(int dir) {
  if (!screenOn) return;
  playSound(1, true);
  uint8_t p = activeUpperPill();
  if (p >= 27 && p <= 32) {
    petFlipX = (dir < 0); petHappyT = min(1.0f, petHappyT + 0.25f);
    petX = constrain(petX + dir * 6.0f, -44.0f, 44.0f);
    if (petZone == 1) { petZone = 0; petZoneEnteredMs = millis(); petX = 0; petY = 14; }
    needsPartialRedraw = true; return;
  }
  if (p == 3) {
    if (!pomoRunning) {
      if (!pomoIsBreak) { pomoSetMinutes = constrain(pomoSetMinutes + dir, 1, 60); pomoSecondsLeft = pomoSetMinutes * 60; }
      else              { pomoBreakMinutes = constrain(pomoBreakMinutes + dir, 1, 30); pomoSecondsLeft = pomoBreakMinutes * 60; }
      needsPartialRedraw = true;
    } else { themeIdx = (themeIdx + dir + 5) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  } else if (p == 5 && !chessRunning && !chessTimeUp) { chessSetMinutes = constrain(chessSetMinutes + dir, 1, 60); chessWhiteSec = chessBlackSec = chessSetMinutes * 60; needsPartialRedraw = true; }
  else if (p == 6 && !eggRunning) { eggSetMinutes = constrain(eggSetMinutes + dir, 1, 90); eggSecondsLeft = eggSetMinutes * 60; needsPartialRedraw = true; }
  else if (p >= 8 && p < 14 && (p - 8) < store.count) {
    int ci = p - 8;
    if (store.apps[ci].type == 0 && !custRun[ci]) { custVal[ci] = constrain((custVal[ci] / 60) + dir, 1, 90) * 60; needsPartialRedraw = true; }
    else if (store.apps[ci].type == 1) { custVal[ci] = constrain(custVal[ci] + dir, 0, store.apps[ci].target); if (custVal[ci] == store.apps[ci].target) playSound(3); needsPartialRedraw = true; }
  } else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) handleCodePillInput(p - 14, 0, dir);
  else { themeIdx = (themeIdx + dir + 5) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
}

void wheelClick() {
  if (!screenOn) { screenOn = true; setBacklightPWM(currentBrightness); needsFullRedraw = true; lowerNeedsFullRedraw = true; playSound(2); return; }
  playSound(2);
  uint8_t p = activeUpperPill();
  if (p >= 27 && p <= 32) {
    petSleeping = false;
    if (petZone == 1) { petZone = 0; petZoneEnteredMs = millis(); petX = 0; petY = 24; petVy = -4.0f; petHappyT = 1.0f; }
    else { petHappyT = 1.0f; petVy = -5.5f; }
    needsPartialRedraw = true; return;
  }
  if (p <= 2 || (p >= 24 && p <= 26)) { themeIdx = (themeIdx + 1) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  else if (p == 3) { pomoRunning = !pomoRunning; needsPartialRedraw = true; }
  else if (p == 4) { swRunning = !swRunning; needsPartialRedraw = true; }
  else if (p == 5) { if (chessTimeUp) { chessTimeUp = false; chessWhiteSec = chessBlackSec = chessSetMinutes * 60; chessTurn = 0; needsFullRedraw = true; } else if (!chessRunning) { chessRunning = true; needsPartialRedraw = true; } else { chessTurn = 1 - chessTurn; needsPartialRedraw = true; } }
  else if (p == 6) { eggRunning = !eggRunning; needsPartialRedraw = true; }
  else if (p == 7) { breathRunning = !breathRunning; if (!breathRunning) breathTick = 0; needsFullRedraw = true; }
  else if (p >= 8 && p < 14 && (p - 8) < store.count) { int ci = p - 8; if (store.apps[ci].type == 0) { custRun[ci] = !custRun[ci]; needsPartialRedraw = true; } else { custVal[ci] = (custVal[ci] < store.apps[ci].target) ? custVal[ci] + 1 : 0; if (custVal[ci] == store.apps[ci].target) playSound(3); needsPartialRedraw = true; } }
  else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) handleCodePillInput(p - 14, 1, 0);
  else if (p >= 18 && p < 24) upAnimPlaying = !upAnimPlaying;
}

void wheelHold() {
  playSound(2);
  uint8_t p = activeUpperPill();
  if (p >= 27 && p <= 32 && !petSleeping && screenOn) { petSleeping = true; petState = 5; needsPartialRedraw = true; return; }
  if (p == 3 && (pomoRunning || pomoIsBreak)) { pomoRunning = false; pomoIsBreak = false; pomoSecondsLeft = pomoSetMinutes * 60; needsFullRedraw = true; }
  else if (p == 4 && (swRunning || swSeconds > 0)) { swRunning = false; swSeconds = 0; needsPartialRedraw = true; }
  else if (p == 5 && (chessRunning || chessWhiteSec != chessSetMinutes*60 || chessBlackSec != chessSetMinutes*60)) { chessRunning = false; chessTimeUp = false; chessWhiteSec = chessBlackSec = chessSetMinutes * 60; chessTurn = 0; needsFullRedraw = true; }
  else if (p == 6 && (eggRunning || eggSecondsLeft != eggSetMinutes*60)) { eggRunning = false; eggSecondsLeft = eggSetMinutes * 60; needsPartialRedraw = true; }
  else if (p >= 8 && p < 14 && (p - 8) < store.count && (custRun[p-8] || (store.apps[p-8].type == 1 && custVal[p-8] > 0))) { resetCustomRuntime(p - 8); needsPartialRedraw = true; }
  else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count && uCodeRun[p-14]) handleCodePillInput(p - 14, 2, 0);
  else {
    screenOn = !screenOn;
    setBacklightPWM(screenOn ? currentBrightness : 0);
    if (screenOn) { petSleeping = false; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
    else { tft.fillScreen(ST77XX_BLACK); tft2.fillScreen(ST77XX_BLACK); }
  }
}

// ================= CALIBRATION PATTERNS =================
uint16_t hsvTo565(float h, float s, float v) {
  float c = v * s, x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f)), m = v - c, r = 0, g = 0, b = 0;
  if      (h < 60)  { r = c; g = x; } else if (h < 120) { r = x; g = c; } else if (h < 180) { g = c; b = x; }
  else if (h < 240) { g = x; b = c; } else if (h < 300) { r = x; b = c; } else { r = c; b = x; }
  return lgfx::color565((uint8_t)((r + m) * 255), (uint8_t)((g + m) * 255), (uint8_t)((b + m) * 255));
}

void drawCalPatternUpper(UpperCanvas& uc, int pat, const uint8_t* jpgData, size_t jpgLen) {
  if (pat == 1) {
    static const uint16_t bars[7] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F};
    for (int i = 0; i < 7; i++) uc.fillRect(i * 34, 0, 35, 165, bars[i]);
    for (int g = 0; g < 16; g++) { uint8_t v = g * 17; uc.fillRect(g * 15, 165, 15, 75, lgfx::color565(v, v, v)); }
    uc.setTextSize(1); uc.setTextColor(0x0000); uc.setCursor(76, 12); uc.print("UPPER CAL: BARS");
  } else if (pat >= 2 && pat <= 6) {
    static const uint16_t solids[5] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x2104};
    uc.fillScreen(solids[pat - 2]); uc.setTextSize(1); uc.setTextColor(pat == 5 ? 0x0000 : 0xFFFF);
    const char* lbl[5] = {"RED 100%", "GREEN 100%", "BLUE 100%", "WHITE 100%", "SHADOW 15% GRAY"};
    uc.setCursor(76, 114); uc.print(lbl[pat - 2]);
  } else if (pat == 7) {
    for (int y = uc.oy; y < uc.oy + 80; y++) for (int x = 0; x < 240; x += 2) {
      uint16_t col;
      if (y < 185) { float dx = x - 120, dy = y - 92, dist = sqrtf(dx * dx + dy * dy); col = (dist < 82) ? hsvTo565(fmodf(atan2f(dy, dx) * 180.0f / PI + 360.0f, 360.0f), dist / 82.0f, 1.0f) : 0x0000; }
      else { uint8_t v = (x * 255) / 239; col = (y < 212) ? lgfx::color565(v, (uint8_t)(v * 0.6f), 0) : lgfx::color565(0, (uint8_t)(v * 0.8f), v); }
      uc.fillRect(x, y, 2, 1, col);
    }
  } else if (pat == 8) {
    for (int x = 0; x < 240; x += 20) uc.drawLine(x, 0, x, 240, 0x3186); for (int y = 0; y < 240; y += 20) uc.drawLine(0, y, 240, y, 0x3186);
    uc.drawLine(120, 0, 120, 240, 0x07FF); uc.drawLine(0, 120, 240, 120, 0x07FF); uc.drawCircle(120, 120, 118, 0xF800); uc.drawCircle(120, 120, 100, 0x07E0);
    uc.setTextSize(1); uc.setTextColor(0xFFFF); uc.setCursor(76, 48); uc.print("240x240 SAFE RING");
  } else {
    if (jpgData && jpgLen > 0) uc.drawJpgMem(jpgData, jpgLen, 0, 0);
    else {
      for (int y = uc.oy; y < uc.oy + 80; y++) { uint16_t bg = (y < 140) ? lgfx::color565(25 + y, 40 + y / 2, 130 - y / 2) : lgfx::color565(20, 22, 28); uc.fillRect(0, y, 240, 1, bg); }
      uc.fillSmoothCircle(120, 96, 44, lgfx::color565(245, 194, 158)); uc.fillSmoothCircle(104, 80, 12, lgfx::color565(255, 232, 214));
      uc.fillRect(36, 158, 38, 28, 0xFD20); uc.fillRect(80, 158, 38, 28, 0x07FF); uc.fillRect(124, 158, 38, 28, 0xF81F); uc.fillRect(168, 158, 38, 28, 0x07E0);
      uc.drawCircle(120, 120, 114, 0x3186); uc.setTextSize(1); uc.setTextColor(0xFFFF); uc.setCursor(74, 200); uc.print("TEST IMAGE CARD");
    }
  }
}

void drawCalPatternLowerBand(int pat, int oy, int W, int H, int bandH, int pxOff, int pyOff) {
  if (pat == 1) {
    static const uint16_t bars[7] = {0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F};
    int bw = max(1, W / 7);
    for (int i = 0; i < 7; i++) spr2.fillRect(i * bw + pxOff, -oy + pyOff, bw + 1, (H * 2) / 3, bars[i]);
    for (int g = 0; g < 8; g++) { uint8_t v = g * 36; spr2.fillRect((g * W) / 8 + pxOff, (H * 2) / 3 - oy + pyOff, W / 8 + 1, H / 3 + 1, lgfx::color565(v, v, v)); }
  } else if (pat >= 2 && pat <= 6) {
    static const uint16_t solids[5] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x2104}; spr2.fillScreen(solids[pat - 2]);
  } else if (pat == 7) {
    for (int y = oy; y < oy + bandH; y += 2) for (int x = 0; x < W; x += 2) spr2.fillRect(x, y - oy, 2, 2, hsvTo565(((float)x / W) * 360.0f, 1.0f, 1.0f - ((float)y / H) * 0.7f));
  } else if (pat == 8) {
    bool land = (currentOri != 0); int maxX = land ? 32 : 18, maxY = land ? 18 : 32;
    int ox = (land ? 0 : 19) + pxOff, py0 = (land ? 19 : 0) + pyOff;
    for (int y = 0; y < maxY; y++) { int sy = py0 + y * 5 - oy; if (sy + 4 <= 0 || sy >= bandH) continue; for (int x = 0; x < maxX; x++) { uint16_t c = (x == 0 || x == maxX - 1 || y == 0 || y == maxY - 1) ? 0xF800 : (((x + y) & 1) ? 0x07FF : 0x2104); spr2.fillRect(ox + x * 5, sy, 4, 4, c); } }
  } else {
    for (int y = oy; y < oy + bandH; y++) spr2.fillRect(0, y - oy, W, 1, lgfx::color565(30 + (y * 160) / H, 20, 140 - (y * 100) / H));
    spr2.fillSmoothCircle(W / 2 + pxOff, H / 2 - 14 - oy + pyOff, 24, lgfx::color565(245, 194, 158));
    spr2.fillRect(10 + pxOff, H - 30 - oy + pyOff, 24, 18, 0xFD20); spr2.fillRect(40 + pxOff, H - 30 - oy + pyOff, 24, 18, 0x07FF);
    spr2.fillRect(70 + pxOff, H - 30 - oy + pyOff, 24, 18, 0xF81F); spr2.fillRect(100 + pxOff, H - 30 - oy + pyOff, 20, 18, 0x07E0);
  }
}

// ================= UPPER & LOWER SCREEN RENDERERS =================
void drawCircularBezel(UpperCanvas& uc, uint16_t ringColor) { uc.fillArc(120, 120, 117, 119, 0, 360, 0x3186); uc.fillArc(120, 120, 114, 116, 0, 360, ringColor); }

void drawSavedAnimOnRound(UpperCanvas& uc, int slotIdx, int frameIdx) {
  if (!animBufU || !loadAnimSlotInto(slotIdx, animBufU, loadedAnimSlotU)) return;
  bool is24 = (animIdx.items[slotIdx].target == 1); int W = is24 ? 24 : 18, H = is24 ? 24 : 32, ox = is24 ? 0 : 57, oy = is24 ? 0 : 8, sz = is24 ? 10 : 7;
  const uint16_t* fr = &animBufU[frameIdx * 576];
  for (int r = 0; r < H; r++) for (int c = 0; c < W; c++) { uint16_t col = fr[r * W + c]; if (col > 0) uc.fillRect(ox + c * sz, oy + r * sz, sz, sz, col); }
}

void drawUpperPass(UpperCanvas& uc, const uint8_t* jpgData, size_t jpgLen) {
  uc.fillScreen(ST77XX_BLACK);
  if (calPattern > 0 && (calTarget == 0 || calTarget == 2)) {
    drawCalPatternUpper(uc, calPattern, jpgData, jpgLen);
  } else {
    uint8_t p = activeUpperPill();
    if (p >= 27 && p <= 32) { drawCharPass(uc); }
    else if (p >= 24 && p < 27 && jpgData && jpgLen > 0) { uc.drawJpgMem(jpgData, jpgLen, 0, 0); }
    else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) { drawCodePill(uc, p - 14); }
    else if (p >= 18 && p < 24 && (p - 18) < animIdx.count) { int ai = p - 18; drawSavedAnimOnRound(uc, ai, upAnimFrame % max(1, (int)animIdx.items[ai].len)); }
    else {
      uint16_t accent = ACCENT_COLORS[themeIdx];
      if (p >= 8 && p < 14 && (p - 8) < store.count) { accent = PIX_PALETTE[store.apps[p - 8].colorIdx & 0x07]; if (accent == 0) accent = 0xFD20; }
      drawCircularBezel(uc, (p == 3 && pomoIsBreak) ? 0x07FF : accent);
      if (p == 0) {
        uc.setTextSize(1); uc.setTextColor(accent); uc.setCursor(86, 48); uc.print("DESK CLOCK");
        uc.fillRoundRect(82, 152, 24, 16, 6, accent); uc.fillRoundRect(134, 152, 24, 16, 6, accent);
        uc.fillSmoothCircle(94, 160, 4, ST77XX_BLACK); uc.fillSmoothCircle(146, 160, 4, ST77XX_BLACK);
        char buf[10]; sprintf(buf, "%02d:%02d", clockHour, clockMin); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(62, 90); uc.print(buf);
        char sb[5]; sprintf(sb, ":%02d", clockSec); uc.setTextSize(2); uc.setTextColor(accent); uc.setCursor(102, 126); uc.print(sb);
        drawProgressDots(uc, clockSec / 60.0f, accent);
      } else if (p == 1) {
        for (int h = 0; h < 12; h++) { float a = (h * 30.0f - 90.0f) * PI / 180.0f; uc.drawWideLine(120 + cos(a)*89, 120 + sin(a)*89, 120 + cos(a)*100, 120 + sin(a)*100, (h % 3 == 0) ? 2.5f : 1.5f, (h % 3 == 0) ? accent : 0x7BEF); }
        float ha = (((clockHour % 12) + clockMin / 60.0f) * 30.0f - 90.0f) * PI / 180.0f, ma = ((clockMin + clockSec / 60.0f) * 6.0f - 90.0f) * PI / 180.0f, sa = (clockSec * 6.0f - 90.0f) * PI / 180.0f;
        uc.drawWideLine(120, 120, 120 + cos(ha)*48, 120 + sin(ha)*48, 4.0f, ST77XX_WHITE); uc.drawWideLine(120, 120, 120 + cos(ma)*74, 120 + sin(ma)*74, 3.0f, 0xBDF7); uc.drawWideLine(120, 120, 120 + cos(sa)*84, 120 + sin(sa)*84, 1.8f, accent); uc.fillSmoothCircle(120, 120, 5, accent);
      } else if (p == 2) {
        if (animBufU && loadAnimSlotInto(0, animBufU, loadedAnimSlotU)) for (int r = 10; r < 22; r++) for (int c = 4; c < 14; c++) { uint16_t col = animBufU[r * 18 + c]; uc.fillRoundRect(75 + (c - 4) * 9, 96 + (r - 10) * 9, 7, 7, 1, col == 0 ? 0x1082 : col); }
        char buf[10]; sprintf(buf, "%02d:%02d", clockHour, clockMin); uc.setTextSize(3); uc.setTextColor(ST77XX_WHITE); uc.setCursor(76, 54); uc.print(buf); drawProgressDots(uc, clockSec / 60.0f, accent);
      } else if (p == 3) {
        uint16_t mc = pomoIsBreak ? 0x07FF : accent; uc.setTextSize(2); uc.setTextColor(mc); uc.setCursor(pomoIsBreak ? 62 : 74, 52); uc.print(pomoIsBreak ? "BREAK TIME" : " POMODORO ");
        char buf[10]; sprintf(buf, "%02d:%02d", pomoSecondsLeft / 60, pomoSecondsLeft % 60); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(62, 98); uc.print(buf);
        uc.setTextSize(2); uc.setTextColor(pomoRunning ? 0x07E0 : 0xFD20); uc.setCursor(74, 150); uc.print(pomoRunning ? (pomoIsBreak ? " RELAXING " : " FOCUSING ") : "  PAUSED  ");
        drawProgressDots(uc, (float)pomoSecondsLeft / max(1, (pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60), mc);
      } else if (p == 4) {
        uc.setTextSize(2); uc.setTextColor(accent); uc.setCursor(66, 52); uc.print("STOPWATCH");
        char buf[10]; sprintf(buf, "%02d:%02d", swSeconds / 60, swSeconds % 60); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(62, 98); uc.print(buf);
        uc.setTextSize(2); uc.setTextColor(swRunning ? 0x07FF : 0xBDF7); uc.setCursor(74, 150); uc.print(swRunning ? " RUNNING  " : "  READY   "); drawProgressDots(uc, (swSeconds % 60) / 60.0f, accent);
      } else if (p == 5) {
        uc.drawWideLine(30, 120, 210, 120, 2.0f, accent); uc.setTextSize(1); uc.setTextColor(0xBDF7); uc.setCursor(104, 42); uc.print("WHITE"); uc.setCursor(104, 134); uc.print("BLACK");
        uc.fillSmoothCircle(58, 74, 6, (chessTurn == 0 && chessRunning) ? 0x07E0 : 0x2104); uc.fillSmoothCircle(58, 166, 6, (chessTurn == 1 && chessRunning) ? 0x07E0 : 0x2104);
        char wb[10], bb[10]; sprintf(wb, "%02d:%02d", chessWhiteSec / 60, chessWhiteSec % 60); sprintf(bb, "%02d:%02d", chessBlackSec / 60, chessBlackSec % 60);
        uc.setTextSize(3); uc.setTextColor(chessTurn == 0 ? ST77XX_WHITE : 0x7BEF); uc.setCursor(76, 64); uc.print(wb); uc.setTextColor(chessTurn == 1 ? ST77XX_WHITE : 0x7BEF); uc.setCursor(76, 156); uc.print(bb);
        if (chessTimeUp) { uc.setTextSize(2); uc.setTextColor(0xF800); uc.setCursor(72, 102); uc.print("TIME UP!"); }
      } else if (p == 6) {
        uc.setTextSize(2); uc.setTextColor(0xFFE0); uc.setCursor(66, 52); uc.print("EGG TIMER");
        char buf[10]; sprintf(buf, "%02d:%02d", eggSecondsLeft / 60, eggSecondsLeft % 60); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(62, 98); uc.print(buf);
        uc.setTextSize(2); uc.setTextColor(eggRunning ? 0x07E0 : 0xFFE0); uc.setCursor(74, 150); uc.print(eggRunning ? " BOILING  " : "  READY   "); drawProgressDots(uc, (float)eggSecondsLeft / max(1, eggSetMinutes * 60), 0xFFE0);
      } else if (p == 7) {
        if (!breathRunning) { uc.setTextSize(2); uc.setTextColor(0x07FF); uc.setCursor(54, 72); uc.print("BOX BREATHE"); uc.setTextSize(1); uc.setTextColor(0xBDF7); uc.setCursor(66, 120); uc.print("4s In - 4s Hold"); uc.setCursor(64, 136); uc.print("4s Out - 4s Hold"); uc.setTextColor(accent); uc.setCursor(70, 165); uc.print("Click to Start"); }
        else { int ph = breathTick / 4, st = breathTick % 4, r = ph == 0 ? 28 + (st + 1) * 10 : ph == 1 ? 68 : ph == 2 ? 68 - (st + 1) * 10 : 28; const char* lbl = ph == 0 ? "INHALE" : ph == 2 ? "EXHALE" : "HOLD"; uint16_t bc = ph == 0 ? 0x07E0 : ph == 1 ? 0xFD20 : ph == 2 ? 0x07FF : 0xF81F; uc.fillArc(120, 120, r - 3, r, 0, 360, bc); uc.setTextSize(2); uc.setTextColor(ST77XX_WHITE); uc.setCursor(120 - strlen(lbl) * 6, 112); uc.print(lbl); }
      } else if (p >= 8 && p < 14 && (p - 8) < store.count) {
        int ci = p - 8; CustomApp& ca = store.apps[ci]; uc.setTextSize(2); uc.setTextColor(accent); uc.setCursor(120 - strlen(ca.name) * 6, 52); uc.print(ca.name);
        if (ca.type == 0) { char buf[10]; sprintf(buf, "%02d:%02d", custVal[ci] / 60, custVal[ci] % 60); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(62, 98); uc.print(buf); uc.setTextSize(2); uc.setTextColor(custRun[ci] ? 0x07E0 : accent); uc.setCursor(74, 150); uc.print(custRun[ci] ? " RUNNING  " : "  PAUSED  "); drawProgressDots(uc, (float)custVal[ci] / max(1, ca.target * 60), accent); }
        else { char buf[12]; sprintf(buf, " %d/%d ", custVal[ci], ca.target); uc.setTextSize(4); uc.setTextColor(ST77XX_WHITE); uc.setCursor(120 - strlen(buf) * 12, 98); uc.print(buf); uc.setTextSize(2); uc.setTextColor(custVal[ci] >= ca.target ? 0x07E0 : accent); uc.setCursor(72, 150); uc.print(custVal[ci] >= ca.target ? "COMPLETE!" : " CLICK +1 "); drawProgressDots(uc, (float)custVal[ci] / max(1, (int)ca.target), accent); }
      }
    }
  }

  if (volOsdActive) {
    uc.fillRoundRect(42, 86, 156, 68, 10, ST77XX_BLACK);
    uc.drawRoundRect(42, 86, 156, 68, 10, 0xFD20);
    char vb[14]; sprintf(vb, "VOL: %d%%", masterVol);
    uc.setTextSize(2); uc.setTextColor(ST77XX_WHITE); uc.setCursor(120 - strlen(vb) * 6, 98); uc.print(vb);
    uc.drawRect(56, 126, 128, 14, 0x7BEF);
    int fw = map(masterVol, 0, 100, 0, 124);
    if (fw > 0) uc.fillRect(58, 128, fw, 10, 0xFD20);
  }
}

void drawUpperUI() {
  if (!screenOn) return;
  uint8_t* jpgData = nullptr; size_t jpgLen = 0;
  uint8_t p = activeUpperPill();
  if (calPattern == 9 && (calTarget == 0 || calTarget == 2)) jpgData = loadFileBytes("/cal_img.jpg", &jpgLen);
  else if (calPattern == 0 && p >= 24 && p < 27 && photoIdx.items[p - 24].valid) jpgData = loadFileBytes(photoFilePath('u', p - 24).c_str(), &jpgLen);
  else if (calPattern == 0 && p >= 27 && p <= 32) ensureCharLoaded(p);

  tft.startWrite();
  for (int band = 0; band < 3; band++) {
    int16_t oy = band * 80 - calStore.scr[0].offY;
    UpperCanvas uc(&spr1, calStore.scr[0].offX, oy);
    drawUpperPass(uc, jpgData, jpgLen);
    applyCalToSprite(spr1, 0, spr1BigEndian);
    spr1.pushSprite(0, band * 80);
    tft.waitDMA();
  }
  tft.endWrite();
  if (jpgData) free(jpgData);
}

void matDrawDigit(int dIdx, int ox, int oy, uint16_t col, int maxX, int maxY) {
  if (dIdx < 0 || dIdx > 10) return; int w = (dIdx == 10) ? 3 : 5;
  for (int r = 0; r < 7; r++) { uint8_t rb = FONT_5X7[dIdx][r]; for (int k = 0; k < w; k++) if ((rb >> (w - 1 - k)) & 1) { int x = ox + k, y = oy + r; if (x >= 0 && x < maxX && y >= 0 && y < maxY) matBuf[y][x] = col; } }
}

void buildLowerMatrixBuffer(bool land, int maxX, int maxY, uint8_t lp) {
  uint16_t accent = ACCENT_COLORS[themeIdx];
  for (int y = 0; y < maxY; y++) for (int x = 0; x < maxX; x++) matBuf[y][x] = 0x1082;

  if (lp == 21) { // Pet Mini Dots (ONLY draws when petZone == 1!)
    if (petZone == 1) {
      if (petSleeping) {
        matBuf[maxY - 2][2] = ((millis() / 700) & 1) ? 0x07FF : 0x18E3;
      } else {
        int px = constrain((int)roundf(lPetX), 0, maxX - 1);
        int py = constrain((int)roundf(lPetY), 0, maxY - 2);
        matBuf[py][px] = 0xFD20;
        matBuf[min(maxY - 1, py + 1)][px] = 0xFFFF;
      }
    }
    return;
  }

  if (lp >= 14 && lp < 18 && (lp - 14) < lCodeMeta.count) {
    String s = String(lScripts[lp - 14]); uint8_t up = activeUpperPill(); int uVal = (up >= 14 && up < 18 && (up - 14) < uCodeMeta.count) ? uCodeVal[up - 14] : clockSec; int pos = 0;
    while (pos < (int)s.length()) {
      int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length(); String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
      if (line.length() == 0 || line.startsWith("@") || line.startsWith("#")) continue;
      int sp = line.indexOf(' '); String cmd = (sp > 0) ? line.substring(0, sp) : line; int lsp = line.lastIndexOf(' ');
      uint16_t col = (lsp > 0 && line.charAt(lsp + 1) == '#') ? parseHex565(line.substring(lsp + 1)) : accent;
      if (cmd == "FILL") { for (int y = 0; y < maxY; y++) for (int x = 0; x < maxX; x++) matBuf[y][x] = col; }
      else if (cmd == "RAIN") { for (int x = 0; x < maxX; x += 2) { int y = (x * 3 + loAnimFrame * 2) % maxY; matBuf[y][x] = col; matBuf[(y + 1) % maxY][x] = ST77XX_WHITE; } }
      else if (cmd == "BAR") { int s1 = line.indexOf(' ', 4), s2 = line.indexOf(' ', s1 + 1); String src = line.substring(4, s1); float mx = max(1.0f, line.substring(s1 + 1, s2).toFloat()); int fw = round(((src == "SS" ? clockSec : uVal) / mx) * (maxX - 2)); for (int x = 1; x < maxX - 1; x++) { matBuf[maxY - 3][x] = (x - 1) < fw ? col : 0x18E3; matBuf[maxY - 2][x] = (x - 1) < fw ? col : 0x18E3; } }
      else if (cmd == "DIGITS") { int s1 = line.indexOf(' ', 7), s2 = line.indexOf(' ', s1 + 1), s3 = line.indexOf(' ', s2 + 1); int ox = line.substring(7, s1).toInt(), oy = line.substring(s1 + 1, s2).toInt(); String src = line.substring(s2 + 1, s3); if (src == "TIME") { if (!land) { matDrawDigit(clockHour / 10, ox, oy, col, maxX, maxY); matDrawDigit(clockHour % 10, ox + 7, oy, col, maxX, maxY); matDrawDigit(clockMin / 10, ox, oy + 9, col, maxX, maxY); matDrawDigit(clockMin % 10, ox + 7, oy + 9, col, maxX, maxY); } else { matDrawDigit(clockHour / 10, ox, oy, col, maxX, maxY); matDrawDigit(clockHour % 10, ox + 6, oy, col, maxX, maxY); matDrawDigit(10, ox + 11, oy, col, maxX, maxY); matDrawDigit(clockMin / 10, ox + 15, oy, col, maxX, maxY); matDrawDigit(clockMin % 10, ox + 21, oy, col, maxX, maxY); } } else { matDrawDigit((uVal / 10) % 10, ox, oy, col, maxX, maxY); matDrawDigit(uVal % 10, ox + 6, oy, col, maxX, maxY); } }
      else { int n[4], nc = 0, c = sp + 1; while (c < (int)line.length() && nc < 4) { int nx = line.indexOf(' ', c); if (nx < 0) nx = line.length(); String t = line.substring(c, nx); if (t.startsWith("#")) break; n[nc++] = t.toInt(); c = nx + 1; } if (cmd == "PIXEL" && nc >= 2 && n[0] >= 0 && n[0] < maxX && n[1] >= 0 && n[1] < maxY) matBuf[n[1]][n[0]] = col; else if (cmd == "RECT" && nc >= 4) { for (int x = n[0]; x < n[0] + n[2]; x++) if (x >= 0 && x < maxX) { if (n[1] >= 0 && n[1] < maxY) matBuf[n[1]][x] = col; if (n[1] + n[3] - 1 >= 0 && n[1] + n[3] - 1 < maxY) matBuf[n[1] + n[3] - 1][x] = col; } for (int y = n[1]; y < n[1] + n[3]; y++) if (y >= 0 && y < maxY) { if (n[0] >= 0 && n[0] < maxX) matBuf[y][n[0]] = col; if (n[0] + n[2] - 1 >= 0 && n[0] + n[2] - 1 < maxX) matBuf[y][n[0] + n[2] - 1] = col; } } else if (cmd == "FILLRECT" && nc >= 4) { for (int y = n[1]; y < n[1] + n[3]; y++) for (int x = n[0]; x < n[0] + n[2]; x++) if (x >= 0 && x < maxX && y >= 0 && y < maxY) matBuf[y][x] = col; } }
    }
  } else if (lp == 0) {
    if (!land) { matDrawDigit(clockHour / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockHour % 10, 10, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockMin / 10, 3, 16, accent, maxX, maxY); matDrawDigit(clockMin % 10, 10, 16, accent, maxX, maxY); }
    else       { matDrawDigit(clockHour / 10, 3, 5, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockHour % 10, 9, 5, ST77XX_WHITE, maxX, maxY); matDrawDigit(10, 14, 5, accent, maxX, maxY); matDrawDigit(clockMin / 10, 18, 5, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockMin % 10, 24, 5, ST77XX_WHITE, maxX, maxY); }
  } else if (lp == 1) {
    int m = pomoSecondsLeft / 60, s = pomoSecondsLeft % 60; uint16_t pc = pomoIsBreak ? 0x07FF : accent; float pr = (float)pomoSecondsLeft / max(1, (pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60);
    if (!land) { matDrawDigit(m / 10, 3, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 10, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(s / 10, 3, 11, pc, maxX, maxY); matDrawDigit(s % 10, 10, 11, pc, maxX, maxY); int fh = round(pr * 14); for (int x = 2; x < 16; x++) for (int y = 27; y < 30; y++) matBuf[y][x] = ((x - 2) < fh) ? pc : 0x18E3; }
    else       { matDrawDigit(m / 10, 3, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 9, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(10, 14, 2, pc, maxX, maxY); matDrawDigit(s / 10, 18, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(s % 10, 24, 2, ST77XX_WHITE, maxX, maxY); int fw = round(pr * 28); for (int x = 0; x < 28; x++) { matBuf[13][2 + x] = (x < fw) ? pc : 0x18E3; matBuf[14][2 + x] = (x < fw) ? pc : 0x18E3; } }
  } else if (lp == 2) {
    uint16_t wC = (chessTurn == 0) ? (chessRunning ? 0x07E0 : ST77XX_WHITE) : 0x2104, bC = (chessTurn == 1) ? (chessRunning ? 0x07E0 : ST77XX_WHITE) : 0x2104;
    if (!land) { for (int y = 2; y < 14; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = wC; for (int x = 1; x < 17; x++) matBuf[15][x] = accent; for (int y = 17; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = bC; }
    else       { for (int y = 2; y < 16; y++) for (int x = 2; x < 14; x++) matBuf[y][x] = wC; for (int y = 1; y < 17; y++) matBuf[y][15] = accent; for (int y = 2; y < 16; y++) for (int x = 17; x < 30; x++) matBuf[y][x] = bC; }
  } else if (lp == 3) {
    int val = (activeUpperPill() == 6) ? eggSecondsLeft : swSeconds; int m = val / 60, s = val % 60;
    if (!land) { matDrawDigit(m / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 10, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(s / 10, 3, 15, accent, maxX, maxY); matDrawDigit(s % 10, 10, 15, accent, maxX, maxY); }
    else       { matDrawDigit(m / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 9, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(10, 14, 4, accent, maxX, maxY); matDrawDigit(s / 10, 18, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(s % 10, 24, 4, ST77XX_WHITE, maxX, maxY); }
  } else if (lp == 4) {
    int ph = breathTick / 4; uint16_t cols[4] = {0x07E0, 0xFD20, 0x07FF, 0xF81F}; uint16_t col = breathRunning ? cols[ph] : 0x07FF;
    int hw = breathRunning ? (ph == 0 ? (breathTick % 4 + 1) * 3 + 2 : ph == 1 ? 14 : ph == 2 ? 14 - (breathTick % 4 + 1) * 3 : 2) : 6;
    if (!land) { for (int y = 30 - hw * 2; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = col; }
    else       { for (int y = 3; y < 15; y++) for (int x = 16 - hw; x < 16 + hw; x++) matBuf[y][x] = col; }
  } else if (lp == 5) {
    uint8_t up = activeUpperPill(); int ci = (up >= 8 && up < 14 && (up - 8) < store.count) ? (up - 8) : 0;
    uint16_t col = PIX_PALETTE[store.apps[ci].colorIdx & 0x07]; float pr = (float)custVal[ci] / max(1, (int)store.apps[ci].target);
    if (!land) { int h = round(pr * 28); for (int y = 30 - h; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = col; }
    else       { int w = round(pr * 28); for (int y = 3; y < 15; y++) for (int x = 2; x < 2 + w; x++) matBuf[y][x] = col; }
  } else if (lp == 6) {
    const char* cup[8] = {"00202000","00020200","01111100","01222110","01222101","01111110","00111100","02222220"}; int sh = loAnimFrame % 2;
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) { uint8_t v = cup[r][c] - '0'; if (v) { int px = (land ? 12 : 5) + c + (r < 2 ? sh : 0), py = (land ? 5 : 12) + r; if (px < maxX && py < maxY) matBuf[py][px] = PIX_PALETTE[v]; } }
  } else {
    for (int x = 0; x < maxX; x += 2) { int y = (x * 3 + loAnimFrame * 2) % maxY; matBuf[y][x] = 0x07FF; matBuf[(y + 1) % maxY][x] = ST77XX_WHITE; }
  }
}

void drawLowerUI() {
  if (!screenOn || !lowerBuf) return;
  int W = tft2.width(), H = tft2.height(), bandH = H / 2;
  bool land = (currentOri != 0);
  int maxX = land ? 32 : 18, maxY = land ? 18 : 32;
  int pxOff = calStore.scr[1].offX, pyOff = calStore.scr[1].offY;
  uint8_t lp = activeLowerPill();

  bool isCal = (calPattern > 0 && (calTarget == 1 || calTarget == 2));
  uint8_t* lJpgData = nullptr; size_t lJpgLen = 0;
  bool isPhoto = (!isCal && lp >= 18 && lp < 21 && lPhotoIdx.items[lp - 18].valid);
  if (isPhoto) lJpgData = loadFileBytes(photoFilePath('l', lp - 18).c_str(), &lJpgLen);
  bool isAnim = (!isCal && !isPhoto && animBufL && lp >= 8 && lp < 14 && (lp - 8) < animIdx.count && loadAnimSlotInto(lp - 8, animBufL, loadedAnimSlotL));

  if (!isCal && !isPhoto && !isAnim) buildLowerMatrixBuffer(land, maxX, maxY, lp);

  tft2.startWrite();
  for (int band = 0; band < 2; band++) {
    int oy = band * bandH;
    spr2.fillScreen(ST77XX_BLACK);
    if (isCal) {
      drawCalPatternLowerBand(calPattern, oy, W, H, bandH, pxOff, pyOff);
    } else if (isPhoto && lJpgData && lJpgLen > 0) {
      spr2.drawJpg(lJpgData, lJpgLen, (land ? 16 : 0) + pxOff, pyOff - oy);
    } else if (isAnim) {
      int ai = lp - 8; int f = loAnimFrame % max(1, (int)animIdx.items[ai].len);
      int sz = land ? 3 : 5, bl = land ? 2 : 4, ox = (land ? 53 : 19) + pxOff, py0 = (land ? 16 : 0) + pyOff;
      const uint16_t* fr = &animBufL[f * 576];
      for (int r = 0; r < 32; r++) {
        int sy = py0 + r * sz - oy; if (sy + bl <= 0 || sy >= bandH) continue;
        for (int c = 0; c < 18; c++) { uint16_t col = fr[r * 18 + c]; spr2.fillRect(ox + c * sz, sy, bl, bl, col == 0 ? 0x1082 : col); }
      }
    } else {
      int ox = (land ? 0 : 19) + pxOff, py0 = (land ? 19 : 0) + pyOff;
      for (int y = 0; y < maxY; y++) {
        int sy = py0 + y * 5 - oy; if (sy + 4 <= 0 || sy >= bandH) continue;
        for (int x = 0; x < maxX; x++) spr2.fillRect(ox + x * 5, sy, 4, 4, matBuf[y][x]);
      }
    }
    applyCalToSprite(spr2, 1, spr2BigEndian);
    spr2.pushSprite(0, oy);
    tft2.waitDMA();
  }
  tft2.endWrite();
  if (lJpgData) free(lJpgData);
}

void flushDraw() {
  if (needsFullRedraw || needsPartialRedraw) {
    drawUpperUI(); drawLowerUI();
    needsFullRedraw = false; needsPartialRedraw = false; lowerNeedsFullRedraw = false;
  }
}

// ================= CORS & API HANDLERS =================
void sendCORS() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "*");
  server.sendHeader("Access-Control-Allow-Private-Network", "true");
}
void reply(int code, const char* type, const String& body) { sendCORS(); server.send(code, type, body); }

void handleRoot() {
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  reply(200, "text/html", "<html><body style='background:#111;color:#fff;font-family:sans-serif;text-align:center;padding:40px;'><h2 style='color:#f59e0b;'>" + String(devName) + " Online</h2><p>IP: <b>" + ip + "</b> | ID: <b>" + devId + "</b></p></body></html>");
}
void handlePing() {
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  reply(200, "application/json", "{\"app\":\"SmartClock\",\"name\":\"" + String(devName) + "\",\"id\":\"" + devId + "\",\"ip\":\"" + ip + "\"}");
}
void handleSetName() {
  String nm = server.arg("plain"); nm.trim();
  if (nm.length() > 0) { nm.substring(0, 16).toCharArray(devName, 17); saveNameFS(); }
  reply(200, "text/plain", String(devName));
}
String escapeJson(const char* s) { String out = ""; while (*s) { if (*s == '\\') out += "\\\\"; else if (*s == '"') out += "\\\""; else if (*s == '\n') out += "\\n"; else if (*s != '\r') out += *s; s++; } return out; }

String calJson(int s) {
  const ScreenCal& c = calStore.scr[s];
  return "{\"invert\":" + String(c.invert) + ",\"bgr\":" + String(c.bgr) + ",\"vcom\":" + String(c.vcom) +
         ",\"gammaPreset\":" + String(c.gammaPreset) + ",\"rGain\":" + String(c.rGain) + ",\"gGain\":" + String(c.gGain) +
         ",\"bGain\":" + String(c.bGain) + ",\"gamma100\":" + String(c.gamma100) + ",\"blackLift\":" + String(c.blackLift) +
         ",\"sat\":" + String(c.sat) + ",\"geom\":" + String(c.geom) + ",\"offX\":" + String(c.offX) + ",\"offY\":" + String(c.offY) + "}";
}

void handleGetStudio() {
  String json = "{\"apps\":[";
  for (int i = 0; i < store.count; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(store.apps[i].name) + "\",\"type\":" + String(store.apps[i].type) + ",\"target\":" + String(store.apps[i].target) + ",\"color\":" + String(store.apps[i].colorIdx) + "}"; }
  json += "],\"anims\":[";
  for (int i = 0; i < animIdx.count; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(animIdx.items[i].name) + "\",\"tgt\":" + String(animIdx.items[i].target) + ",\"len\":" + String(animIdx.items[i].len) + ",\"fps\":" + String(animIdx.items[i].fps) + ",\"partner\":" + String(animIdx.items[i].partner) + "}"; }
  json += "],\"uScripts\":[";
  for (int i = 0; i < uCodeMeta.count; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(uCodeMeta.names[i]) + "\",\"partner\":" + String(uCodeMeta.partners[i]) + ",\"code\":\"" + escapeJson(uScripts[i]) + "\"}"; }
  json += "],\"lScripts\":[";
  for (int i = 0; i < lCodeMeta.count; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(lCodeMeta.names[i]) + "\",\"partner\":" + String(lCodeMeta.partners[i]) + ",\"code\":\"" + escapeJson(lScripts[i]) + "\"}"; }
  json += "],\"sfx\":[";
  for (int i = 0; i < 4; i++) { if (i > 0) json += ","; SfxSlot& sl = sfxStore.slots[i]; json += "{\"name\":\"" + String(sl.name) + "\",\"mode\":" + String(sl.mode) + ",\"steps\":["; for (int j = 0; j < sl.count; j++) { if (j > 0) json += ","; json += "[" + String(sl.steps[j].freq) + "," + String(sl.steps[j].duty) + "," + String(sl.steps[j].ms) + "]"; } json += "]}"; }
  json += "],\"vibe\":[";
  for (int i = 0; i < 4; i++) { if (i > 0) json += ","; VibeSlot& vs = vibeStore.slots[i]; json += "{\"name\":\"" + String(vs.name) + "\",\"steps\":["; for (int j = 0; j < vs.count; j++) { if (j > 0) json += ","; json += "[" + String(vs.steps[j].pwr) + "," + String(vs.steps[j].ms) + "]"; } json += "]}"; }
  json += "],\"vibeAutoSync\":" + String(vibeAutoSync ? "true" : "false") + ",\"photos\":[";
  for (int i = 0; i < MAX_PHOTOS; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(photoIdx.items[i].name) + "\",\"valid\":" + String(photoIdx.items[i].valid) + ",\"partner\":" + String(photoIdx.items[i].partner) + "}"; }
  json += "],\"lPhotos\":[";
  for (int i = 0; i < MAX_PHOTOS; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(lPhotoIdx.items[i].name) + "\",\"valid\":" + String(lPhotoIdx.items[i].valid) + ",\"partner\":" + String(lPhotoIdx.items[i].partner) + "}"; }
  json += "],\"pets\":[";
  for (int i = 0; i < MAX_CUSTOM_PETS; i++) { if (i > 0) json += ","; json += "{\"name\":\"" + String(petIdx.items[i].name) + "\",\"valid\":" + String(petIdx.items[i].valid) + ",\"partner\":" + String(petIdx.items[i].partner) + "}"; }
  json += "],\"cal\":[" + calJson(0) + "," + calJson(1) + "],\"calPat\":" + String(calPattern) + ",\"calTgt\":" + String(calTarget) + "}";
  reply(200, "application/json", json);
}

void handleSetCal() {
  String b = server.arg("plain"); int vals[15], vc = 0, pos = 0;
  while (pos <= (int)b.length() && vc < 15) { int bar = b.indexOf('|', pos); if (bar < 0) bar = b.length(); vals[vc++] = b.substring(pos, bar).toInt(); pos = bar + 1; }
  if (vc >= 11) {
    int s = constrain(vals[0], 0, 1); ScreenCal& c = calStore.scr[s]; uint8_t prevGeom = c.geom;
    c.invert = vals[1] ? 1 : 0; c.bgr = vals[2] ? 1 : 0; c.vcom = (vals[3] == 255) ? 255 : constrain(vals[3], 0, 63);
    c.gammaPreset = constrain(vals[4], 0, 3); c.rGain = constrain(vals[5], 50, 150); c.gGain = constrain(vals[6], 50, 150); c.bGain = constrain(vals[7], 50, 150);
    c.gamma100 = constrain(vals[8], 60, 180); c.blackLift = constrain(vals[9], 0, 40); c.sat = constrain(vals[10], 50, 150);
    if (vc >= 14) { c.geom = vals[11] ? 1 : 0; c.offX = (int8_t)constrain(vals[12], -8, 8); c.offY = (int8_t)constrain(vals[13], -8, 8); }
    rebuildCalLut(s); applyHwPanelCal(s);
    if (s == 1 && c.geom != prevGeom) { tft2.setGeom(c.geom); setOrientation(currentOri); }
    if ((vc >= 15 && vals[14] == 1) || (vc == 12 && vals[11] == 1)) saveCalFS();
    needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw();
  }
  reply(200, "text/plain", "OK");
}

void handleSaveCalImg() {
  String hex = server.arg("plain"); hex.trim();
  uint32_t len = min((uint32_t)(hex.length() / 2), (uint32_t)36000);
  if (len > 100) {
    File f = LittleFS.open("/cal_img.jpg", "w");
    if (f) { for (uint32_t i = 0; i < len; i++) { char t[3] = { hex[i*2], hex[i*2+1], 0 }; f.write((uint8_t)strtoul(t, NULL, 16)); } f.close(); }
    calPattern = 9; needsFullRedraw = true; flushDraw();
  }
  reply(200, "text/plain", "OK");
}

void handleSavePhoto() {
  String b = server.arg("plain");
  int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1), p3 = b.indexOf('|', p2 + 1), p4 = b.indexOf('|', p3 + 1);
  if (p1 > 0 && p2 > p1 && p3 > p2 && p4 > p3) {
    char scr = b.charAt(0);
    int slot = constrain(b.substring(p1 + 1, p2).toInt(), 0, MAX_PHOTOS - 1);
    PhotoIndex& pi = (scr == 'l') ? lPhotoIdx : photoIdx;
    b.substring(p2 + 1, p3).toCharArray(pi.items[slot].name, 13);
    pi.items[slot].partner = constrain(b.substring(p3 + 1, p4).toInt(), 0, 255);
    String hex = b.substring(p4 + 1);
    uint32_t len = min((uint32_t)(hex.length() / 2), (uint32_t)36000);
    if (len > 100) {
      File f = LittleFS.open(photoFilePath(scr, slot), "w");
      if (f) { for (uint32_t i = 0; i < len; i++) { char t[3] = { hex[i*2], hex[i*2+1], 0 }; f.write((uint8_t)strtoul(t, NULL, 16)); } f.close(); }
      pi.items[slot].valid = 1; savePhotoIdxFS(scr);
      needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw(); playSound(2);
    }
  }
  reply(200, "text/plain", "OK");
}

void handleDelPhoto() {
  char scr = server.hasArg("scr") ? server.arg("scr").charAt(0) : 'u';
  int slot = constrain(server.arg("val").toInt(), 0, MAX_PHOTOS - 1);
  PhotoIndex& pi = (scr == 'l') ? lPhotoIdx : photoIdx;
  pi.items[slot].valid = 0; pi.items[slot].name[0] = 0;
  LittleFS.remove(photoFilePath(scr, slot));
  for (int o = 0; o < 3; o++) { if (scr == 'u' && layout.upper[o] == 24 + slot) layout.upper[o] = 0; else if (scr == 'l' && layout.lower[o] == 18 + slot) layout.lower[o] = 0; }
  savePhotoIdxFS(scr); saveLayoutFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw();
  reply(200, "text/plain", "OK");
}

void handleGetPhoto() {
  char scr = server.hasArg("scr") ? server.arg("scr").charAt(0) : 'u';
  int slot = constrain(server.arg("val").toInt(), 0, MAX_PHOTOS - 1);
  File f = LittleFS.open(photoFilePath(scr, slot), "r");
  if (!f || f.size() == 0) { if (f) f.close(); reply(404, "text/plain", "Not found"); return; }
  sendCORS(); server.streamFile(f, "image/jpeg"); f.close();
}

void handleSaveCpetState() {
  // Body: slot|stateIdx|NAME|fps|partner|hex(4608 chars = 2 frames of 24x24)
  String b = server.arg("plain"); int p[5], cur = 0;
  for (int k = 0; k < 5; k++) { p[k] = b.indexOf('|', cur); if (p[k] < 0) { reply(400, "text/plain", "ERR"); return; } cur = p[k] + 1; }
  int slot = constrain(b.substring(0, p[0]).toInt(), 0, MAX_CUSTOM_PETS - 1);
  int stIdx = constrain(b.substring(p[0] + 1, p[1]).toInt(), 0, CHAR_STATES - 1);
  String nm = b.substring(p[1] + 1, p[2]);
  uint8_t fps = constrain(b.substring(p[2] + 1, p[3]).toInt(), 1, 10);
  uint8_t ptr = constrain(b.substring(p[3] + 1, p[4]).toInt(), 0, 255);
  String hex = b.substring(p[4] + 1);
  if ((int)hex.length() < CHAR_FRAMES * 576 * 4) { reply(400, "text/plain", "LEN"); return; }

  CharPack* cp = (CharPack*)malloc(sizeof(CharPack));
  if (!cp) { reply(500, "text/plain", "NOMEM"); return; }
  File rf = LittleFS.open(cpetFilePath(slot), "r");
  if (rf && rf.size() == sizeof(CharPack)) { rf.read((uint8_t*)cp, sizeof(CharPack)); rf.close(); }
  else { if (rf) rf.close(); buildBuiltinCat(cp); }

  nm.toCharArray(cp->name, 13); cp->fps = fps; cp->partner = ptr;
  for (int f = 0; f < CHAR_FRAMES; f++) for (int i = 0; i < 576; i++) {
    int off = (f * 576 + i) * 4;
    char tmp[5] = { hex[off], hex[off+1], hex[off+2], hex[off+3], 0 };
    cp->frames[stIdx][f][i] = (uint16_t)strtoul(tmp, NULL, 16);
  }
  File wf = LittleFS.open(cpetFilePath(slot), "w");
  if (wf) { wf.write((uint8_t*)cp, sizeof(CharPack)); wf.close(); }
  free(cp);

  nm.toCharArray(petIdx.items[slot].name, 13); petIdx.items[slot].valid = 1; petIdx.items[slot].partner = ptr;
  savePetIdxFS(); loadedCharId = -1;
  if (stIdx == CHAR_STATES - 1) { needsFullRedraw = true; flushDraw(); playSound(2); }
  reply(200, "text/plain", "OK");
}

void handleGetCpetState() {
  int id = server.arg("val").toInt();
  int stIdx = constrain(server.arg("st").toInt(), 0, CHAR_STATES - 1);
  CharPack* cp = (CharPack*)malloc(sizeof(CharPack));
  if (!cp) { reply(500, "text/plain", "NOMEM"); return; }
  bool ok = false;
  if (id == 27) { buildBuiltinCat(cp); ok = true; }
  else if (id == 28) { buildBuiltinRobo(cp); ok = true; }
  else if (id == 29) { buildBuiltinSlime(cp); ok = true; }
  else if (id >= 30 && id < 30 + MAX_CUSTOM_PETS) {
    File f = LittleFS.open(cpetFilePath(id - 30), "r");
    if (f && f.size() == sizeof(CharPack)) { f.read((uint8_t*)cp, sizeof(CharPack)); f.close(); ok = true; }
    else if (f) f.close();
  }
  if (!ok) { free(cp); reply(404, "text/plain", "Not found"); return; }
  String j = "{\"name\":\"" + String(cp->name) + "\",\"fps\":" + String(cp->fps) + ",\"partner\":" + String(cp->partner) + ",\"hex\":\"";
  j.reserve(CHAR_FRAMES * 576 * 4 + 64);
  const char hm[] = "0123456789abcdef";
  for (int f = 0; f < CHAR_FRAMES; f++) for (int i = 0; i < 576; i++) {
    uint16_t c = cp->frames[stIdx][f][i];
    j += hm[(c>>12)&15]; j += hm[(c>>8)&15]; j += hm[(c>>4)&15]; j += hm[c&15];
  }
  j += "\"}"; free(cp);
  reply(200, "application/json", j);
}

void handleDelCpet() {
  int slot = constrain(server.arg("val").toInt(), 0, MAX_CUSTOM_PETS - 1);
  petIdx.items[slot].valid = 0; petIdx.items[slot].name[0] = 0;
  LittleFS.remove(cpetFilePath(slot));
  for (int o = 0; o < 3; o++) if (layout.upper[o] == 30 + slot) layout.upper[o] = 0;
  savePetIdxFS(); saveLayoutFS(); loadedCharId = -1; needsFullRedraw = true; flushDraw();
  reply(200, "text/plain", "OK");
}

void parseStepsString(const String& str, int slotIdx, bool isPreview) {
  SfxSlot& dst = isPreview ? previewSlot : sfxStore.slots[constrain(slotIdx, 0, 3)]; dst.count = 0; int pos = 0;
  while (pos < (int)str.length() && dst.count < MAX_SFX_STEPS) {
    int semi = str.indexOf(';', pos); if (semi < 0) semi = str.length(); String tok = str.substring(pos, semi); pos = semi + 1;
    int c1 = tok.indexOf(','), c2 = tok.indexOf(',', c1 + 1);
    if (c1 > 0 && c2 > c1) { dst.steps[dst.count].freq = constrain(tok.substring(0, c1).toInt(), 0, 5000); dst.steps[dst.count].duty = constrain(tok.substring(c1 + 1, c2).toInt(), 0, 128); dst.steps[dst.count].ms = constrain(tok.substring(c2 + 1).toInt(), 1, 2000); dst.count++; }
  }
}

void parseVibeString(const String& str, int slotIdx, bool isPreview) {
  VibeSlot& dst = isPreview ? vibePreview : vibeStore.slots[constrain(slotIdx, 0, 3)]; dst.count = 0; int pos = 0;
  while (pos < (int)str.length() && dst.count < MAX_VIBE_STEPS) {
    int semi = str.indexOf(';', pos); if (semi < 0) semi = str.length(); String tok = str.substring(pos, semi); pos = semi + 1; int c1 = tok.indexOf(',');
    if (c1 > 0) { dst.steps[dst.count].pwr = constrain(tok.substring(0, c1).toInt(), 0, 255); dst.steps[dst.count].ms = constrain(tok.substring(c1 + 1).toInt(), 1, 2000); dst.count++; }
  }
}

void handleTestSfx()  { parseStepsString(server.arg("plain"), -1, true); previewSlot.mode = 0; triggerSfx(-1, true, 3, false); reply(200, "text/plain", "OK"); }
void handleSaveSfx()  { String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1); if (p1 >= 0 && p2 > p1) { int slot = constrain(b.substring(0, p1).toInt(), 0, 3); b.substring(p1 + 1, p2).toCharArray(sfxStore.slots[slot].name, 15); sfxStore.slots[slot].mode = 0; parseStepsString(b.substring(p2 + 1), slot, false); saveSfxFS(); playSound(slot + 1); } reply(200, "text/plain", "OK"); }
void handleTestVibe() { parseVibeString(server.arg("plain"), -1, true); triggerVibe(-1, true, 3, false); reply(200, "text/plain", "OK"); }
void handleSaveVibe() { String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1); if (p1 >= 0 && p2 > p1) { int slot = constrain(b.substring(0, p1).toInt(), 0, 3); b.substring(p1 + 1, p2).toCharArray(vibeStore.slots[slot].name, 15); parseVibeString(b.substring(p2 + 1), slot, false); saveVibeFS(); triggerVibe(slot, false, slot + 1, false); } reply(200, "text/plain", "OK"); }

void handleSaveWav() {
  if (!wavBuf) { reply(500, "text/plain", "NO MEM"); return; }
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1);
  if (p1 >= 0 && p2 > p1) {
    int slot = constrain(b.substring(0, p1).toInt(), 0, 3); b.substring(p1 + 1, p2).toCharArray(sfxStore.slots[slot].name, 15);
    String hex = b.substring(p2 + 1); uint32_t len = min((uint32_t)(hex.length() / 2), (uint32_t)MAX_WAV_BYTES); stopAllAudio();
    for (uint32_t i = 0; i < len; i++) { char tmp[3] = { hex[i * 2], hex[i * 2 + 1], 0 }; wavBuf[i] = (uint8_t)strtoul(tmp, NULL, 16); }
    File f = LittleFS.open(wavFilePath(slot), "w"); if (f) { f.write(wavBuf, len); f.close(); }
    loadedWavSlot = slot; loadedWavLen = len; sfxStore.slots[slot].mode = 1; saveSfxFS();
  }
  reply(200, "text/plain", "OK");
}

void handleSaveApp() {
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1), p3 = b.indexOf('|', p2 + 1);
  if (p1 > 0 && p2 > p1 && p3 > p2) {
    uint8_t idx = (store.count < MAX_CUSTOM_APPS) ? store.count++ : (MAX_CUSTOM_APPS - 1);
    b.substring(0, p1).toCharArray(store.apps[idx].name, 13); store.apps[idx].type = constrain(b.substring(p1 + 1, p2).toInt(), 0, 1);
    store.apps[idx].target = constrain(b.substring(p2 + 1, p3).toInt(), 1, 99); store.apps[idx].colorIdx = constrain(b.substring(p3 + 1).toInt(), 1, 7);
    resetCustomRuntime(idx); saveAppsFS(); playSound(2);
  }
  reply(200, "text/plain", "OK");
}

void handleDelApp() {
  int idx = server.arg("val").toInt();
  if (idx >= 0 && idx < store.count) {
    for (int i = idx; i < store.count - 1; i++) { store.apps[i] = store.apps[i + 1]; custVal[i] = custVal[i + 1]; custRun[i] = custRun[i + 1]; }
    store.count--; for (int o = 0; o < 3; o++) { if (layout.upper[o] == 8 + idx) layout.upper[o] = 0; else if (layout.upper[o] > 8 + idx && layout.upper[o] < 14) layout.upper[o]--; }
    saveAppsFS(); saveLayoutFS(); needsFullRedraw = true; flushDraw();
  }
  reply(200, "text/plain", "OK");
}

void handleSaveCode() {
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1);
  if (p1 > 0 && p2 > p1) {
    char scr = b.charAt(0); int req = b.substring(p1 + 1, p2).toInt(); String code = b.substring(p2 + 1); code.replace("\r", "");
    CodeMeta& cm = (scr == 'u') ? uCodeMeta : lCodeMeta;
    int slot = (req >= 0 && req < cm.count) ? req : ((cm.count < MAX_CODE_PILLS) ? cm.count++ : MAX_CODE_PILLS - 1);
    if (scr == 'u') { code.toCharArray(uScripts[slot], MAX_CODE_LEN); parseScriptMeta(uScripts[slot], uCodeMeta.names[slot], &uCodeMeta.partners[slot], &uCodeVal[slot], &uCodeRun[slot]); if (activeUpperPill() == 14 + slot) needsFullRedraw = true; }
    else            { code.toCharArray(lScripts[slot], MAX_CODE_LEN); parseScriptMeta(lScripts[slot], lCodeMeta.names[slot], &lCodeMeta.partners[slot], nullptr, nullptr); if (activeLowerPill() == 14 + slot) lowerNeedsFullRedraw = true; }
    saveCodeMetaFS(scr); saveScriptFS(scr, slot); playSound(2); flushDraw(); reply(200, "text/plain", String(slot)); return;
  }
  reply(400, "text/plain", "ERR");
}

void handleDelCode() {
  char scr = server.arg("scr").charAt(0); int idx = server.arg("val").toInt(); CodeMeta& cm = (scr == 'u') ? uCodeMeta : lCodeMeta;
  if (idx >= 0 && idx < cm.count) {
    for (int i = idx; i < cm.count - 1; i++) {
      if (scr == 'u') { strcpy(uScripts[i], uScripts[i + 1]); parseScriptMeta(uScripts[i], uCodeMeta.names[i], &uCodeMeta.partners[i], &uCodeVal[i], &uCodeRun[i]); }
      else            { strcpy(lScripts[i], lScripts[i + 1]); parseScriptMeta(lScripts[i], lCodeMeta.names[i], &lCodeMeta.partners[i], nullptr, nullptr); }
      saveScriptFS(scr, i);
    }
    cm.count--; LittleFS.remove(scriptPath(scr, cm.count));
    for (int o = 0; o < 3; o++) { uint8_t* a = (scr == 'u') ? &layout.upper[o] : &layout.lower[o]; if (*a == 14 + idx) *a = 0; else if (*a > 14 + idx && *a < 18) (*a)--; }
    saveCodeMetaFS(scr); saveLayoutFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw();
  }
  reply(200, "text/plain", "OK");
}

void handleGetAnim() {
  int idx = server.arg("val").toInt(); if (idx < 0 || idx >= animIdx.count) { reply(404, "text/plain", "Not found"); return; }
  uint16_t* tmpBuf = (uint16_t*)malloc(MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
  if (!tmpBuf) { reply(500, "text/plain", "NOMEM"); return; }
  int dummySlot = -1;
  if (!loadAnimSlotInto(idx, tmpBuf, dummySlot)) { free(tmpBuf); reply(404, "text/plain", "ERR"); return; }
  AnimMeta& m = animIdx.items[idx];
  String json = "{\"name\":\"" + String(m.name) + "\",\"tgt\":" + String(m.target) + ",\"len\":" + String(m.len) + ",\"fps\":" + String(m.fps) + ",\"partner\":" + String(m.partner) + ",\"hex\":\"";
  json.reserve(m.len * 576 * 4 + 90); const char hm[] = "0123456789abcdef";
  for (int f = 0; f < m.len; f++) for (int i = 0; i < 576; i++) { uint16_t c = tmpBuf[f * 576 + i]; json += hm[(c>>12)&15]; json += hm[(c>>8)&15]; json += hm[(c>>4)&15]; json += hm[c&15]; }
  json += "\"}"; free(tmpBuf); reply(200, "application/json", json);
}

void handleSaveAnim() {
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1+1), p3 = b.indexOf('|', p2+1), p4 = b.indexOf('|', p3+1), p5 = b.indexOf('|', p4+1), p6 = b.indexOf('|', p5+1);
  if (p1 > 0 && p2 > p1 && p3 > p2 && p4 > p3 && p5 > p4 && p6 > p5) {
    int reqIdx = b.substring(0, p1).toInt(), slot = (reqIdx >= 0 && reqIdx < animIdx.count) ? reqIdx : ((animIdx.count < MAX_SAVED_ANIMS) ? animIdx.count++ : MAX_SAVED_ANIMS - 1);
    b.substring(p1 + 1, p2).toCharArray(animIdx.items[slot].name, 13); animIdx.items[slot].target = b.substring(p2 + 1, p3).toInt() ? 1 : 0;
    uint8_t newLen = constrain(b.substring(p3 + 1, p4).toInt(), 1, MAX_ANIM_FRAMES), newFps = constrain(b.substring(p4 + 1, p5).toInt(), 1, 10);
    animIdx.items[slot].partner = constrain(b.substring(p5 + 1, p6).toInt(), 0, 255); String hex = b.substring(p6 + 1);
    uint16_t* tmpBuf = (uint16_t*)malloc(MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
    if (tmpBuf && (int)hex.length() >= newLen * 576 * 4) {
      memset(tmpBuf, 0, MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
      for (int f = 0; f < newLen; f++) for (int i = 0; i < 576; i++) { char tmp[5] = { hex[(f*576+i)*4], hex[(f*576+i)*4+1], hex[(f*576+i)*4+2], hex[(f*576+i)*4+3], 0 }; tmpBuf[f * 576 + i] = (uint16_t)strtoul(tmp, NULL, 16); }
      animIdx.items[slot].len = newLen; animIdx.items[slot].fps = newFps; saveAnimSlotFS(slot, tmpBuf); free(tmpBuf);
      loadedAnimSlotU = -1; loadedAnimSlotL = -1; saveAnimIdxFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; playSound(2); flushDraw();
      reply(200, "text/plain", String(slot)); return;
    }
    if (tmpBuf) free(tmpBuf);
  }
  reply(400, "text/plain", "ERR");
}

void handleDelAnim() {
  int idx = server.arg("val").toInt();
  uint16_t* tmpBuf = (uint16_t*)malloc(MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
  if (tmpBuf && idx >= 0 && idx < animIdx.count && animIdx.count > 1) {
    for (int i = idx; i < animIdx.count - 1; i++) { animIdx.items[i] = animIdx.items[i + 1]; int ds = -1; if (loadAnimSlotInto(i + 1, tmpBuf, ds)) saveAnimSlotFS(i, tmpBuf); }
    animIdx.count--; LittleFS.remove(animFilePath(animIdx.count));
    for (int o = 0; o < 3; o++) { if (layout.lower[o] == 8 + idx) layout.lower[o] = 0; else if (layout.lower[o] > 8 + idx && layout.lower[o] < 14) layout.lower[o]--; if (layout.upper[o] == 18 + idx) layout.upper[o] = 0; else if (layout.upper[o] > 18 + idx && layout.upper[o] < 24) layout.upper[o]--; }
    loadedAnimSlotU = -1; loadedAnimSlotL = -1; saveAnimIdxFS(); saveLayoutFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw();
  }
  if (tmpBuf) free(tmpBuf);
  reply(200, "text/plain", "OK");
}

void handleCmd() {
  String a = server.arg("a");
  if (a == "left") wheelTurn(-1);
  else if (a == "right") wheelTurn(1);
  else if (a == "click") wheelClick();
  else if (a == "hold") wheelHold();
  else if (a == "testsfx") playSound(constrain(server.arg("val").toInt(), 0, 3) + 1);
  else if (a == "testvibe") triggerVibe(constrain(server.arg("val").toInt(), 0, 3), false, 3, false);
  else if (a == "vibetoggle") { vibeEnabled = !vibeEnabled; saveVibeFS(); }
  else if (a == "vibeautolink") { vibeAutoSync = !vibeAutoSync; saveVibeFS(); }
  else if (a == "syncvibeslot") { int s = constrain(server.arg("val").toInt(), 0, 3); buildVibeFromAudioSlot(s, vibeStore.slots[s]); saveVibeFS(); triggerVibe(s, false, s + 1, false); }
  else if (a == "vibestr") { masterVibe = constrain(server.arg("val").toInt(), 0, 100); saveVibeFS(); triggerVibe(0, false, 1, true); }
  else if (a == "calmode") { calPattern = constrain(server.arg("val").toInt(), 0, 9); if (server.hasArg("tgt")) calTarget = constrain(server.arg("tgt").toInt(), 0, 2); needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  else if (a == "calreset") { int s = constrain(server.arg("scr").toInt(), 0, 1); calStore.scr[s] = {(uint8_t)(s == 0 ? 1 : 0), 0, 255, 0, 100, 100, 100, 100, 0, 100, 0, 0, 0}; rebuildCalLut(s); applyHwPanelCal(s); if (s == 1) { tft2.setGeom(0); setOrientation(currentOri); } saveCalFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  else if (a == "orient") { int m = server.arg("val").toInt(); setOrientation(m); currentTiltAngle = (m == 1) ? -90 : (m == 2 ? 90 : 0); }
  else if (a == "setpair") {
    int ori = constrain(server.arg("ori").toInt(), 0, 2); layout.upper[ori] = constrain(server.arg("u").toInt(), 0, 32); layout.lower[ori] = constrain(server.arg("l").toInt(), 0, 21);
    saveLayoutFS(); if (ori == currentOri) { petZone = 0; petZoneEnteredMs = millis(); if (layout.upper[ori] >= 27) ensureCharLoaded(layout.upper[ori]); needsFullRedraw = true; lowerNeedsFullRedraw = true; } playSound(2);
  } else if (a == "setslot") {
    String scr = server.arg("scr"); int ori = constrain(server.arg("ori").toInt(), 0, 2), pill = server.arg("pill").toInt();
    if (scr == "u") {
      layout.upper[ori] = constrain(pill, 0, 32);
      if (pill >= 14 && pill < 18 && uCodeMeta.partners[pill - 14] != 255) layout.lower[ori] = uCodeMeta.partners[pill - 14];
      else if (pill >= 18 && pill < 24 && (pill - 18) < animIdx.count && animIdx.items[pill - 18].partner != 255) layout.lower[ori] = animIdx.items[pill - 18].partner;
      else if (pill >= 24 && pill < 27 && photoIdx.items[pill - 24].partner != 255) layout.lower[ori] = photoIdx.items[pill - 24].partner;
      else if (pill >= 27 && pill <= 29) layout.lower[ori] = 21;
      else if (pill >= 30 && pill <= 32) layout.lower[ori] = (petIdx.items[pill - 30].partner != 255) ? petIdx.items[pill - 30].partner : 21;
      if (ori == currentOri && pill >= 18 && pill < 24) loadAnimSlotInto(pill - 18, animBufU, loadedAnimSlotU);
      if (ori == currentOri && pill >= 27) { petZone = 0; petZoneEnteredMs = millis(); ensureCharLoaded(pill); }
    } else if (scr == "l") {
      layout.lower[ori] = constrain(pill, 0, 21);
      if (pill >= 8 && pill < 14 && (pill - 8) < animIdx.count && animIdx.items[pill - 8].partner != 255) layout.upper[ori] = animIdx.items[pill - 8].partner;
      else if (pill >= 14 && pill < 18 && lCodeMeta.partners[pill - 14] != 255) layout.upper[ori] = lCodeMeta.partners[pill - 14];
      else if (pill >= 18 && pill < 21 && lPhotoIdx.items[pill - 18].partner != 255) layout.upper[ori] = lPhotoIdx.items[pill - 18].partner;
      if (ori == currentOri && pill >= 8 && pill < 14) loadAnimSlotInto(pill - 8, animBufL, loadedAnimSlotL);
    }
    saveLayoutFS(); if (ori == currentOri) { needsFullRedraw = true; lowerNeedsFullRedraw = true; } playSound(2);
  } else if (a == "mute") isMuted = !isMuted;
  else if (a == "vol") {
    masterVol = constrain(server.arg("val").toInt(), 0, 100);
    saveVolFS(); playSound(1, true);
    volOsdActive = true; volOsdUntil = millis() + 1400; needsFullRedraw = true;
  }
  else if (a == "autobright") { autoBrightness = !autoBrightness; if (!autoBrightness && screenOn) { currentBrightness = 255; setBacklightPWM(255); } }
  else if (a == "bright") { autoBrightness = false; currentBrightness = map(constrain(server.arg("val").toInt(), 8, 100), 0, 100, 0, 255); if (screenOn) setBacklightPWM(currentBrightness); }
  flushDraw();
  reply(200, "text/plain", "OK");
}

void handleStatus() {
  int pct = map(currentBrightness, 0, 255, 0, 100);
  String j = "{";
  j += "\"name\":\"" + String(devName) + "\",\"id\":\"" + devId + "\",";
  j += "\"ori\":" + String(currentOri) + ",\"angle\":" + String(currentTiltAngle) + ",\"theme\":" + String(themeIdx) + ",";
  j += "\"uLay\":[" + String(layout.upper[0]) + "," + String(layout.upper[1]) + "," + String(layout.upper[2]) + "],";
  j += "\"lLay\":[" + String(layout.lower[0]) + "," + String(layout.lower[1]) + "," + String(layout.lower[2]) + "],";
  j += "\"on\":" + String(screenOn ? "true" : "false") + ",\"muted\":" + String(isMuted ? "true" : "false") + ",\"vol\":" + String(masterVol) + ",\"volOsd\":" + String(volOsdActive ? "true" : "false") + ",";
  j += "\"vibeOn\":" + String(vibeEnabled ? "true" : "false") + ",\"vibeStr\":" + String(masterVibe) + ",\"vibeAuto\":" + String(vibeAutoSync ? "true" : "false") + ",\"auto\":" + String(autoBrightness ? "true" : "false") + ",";
  j += "\"bright\":" + String(pct) + ",\"ldr\":" + String((int)smoothedLDR) + ",";
  j += "\"calPat\":" + String(calPattern) + ",\"calTgt\":" + String(calTarget) + ",";
  j += "\"petZone\":" + String(petZone) + ",\"petState\":" + String(petState) + ",\"petFlip\":" + String(petFlipX ? "true" : "false") + ",\"petX\":" + String((int)petX) + ",\"petY\":" + String((int)petY) + ",\"lPetX\":" + String((int)roundf(lPetX)) + ",\"lPetY\":" + String((int)roundf(lPetY)) + ",\"petSleep\":" + String(petSleeping ? "true" : "false") + ",";
  j += "\"hh\":" + String(clockHour) + ",\"mm\":" + String(clockMin) + ",\"ss\":" + String(clockSec) + ",\"dow\":" + String(clockDow) + ",\"date\":" + String(clockDate) + ",";
  j += "\"pomoMin\":" + String(pomoSetMinutes) + ",\"pomoBreakMin\":" + String(pomoBreakMinutes) + ",\"pomoBreak\":" + String(pomoIsBreak ? "true" : "false") + ",\"pomoSec\":" + String(pomoSecondsLeft) + ",\"pomoRun\":" + String(pomoRunning ? "true" : "false") + ",";
  j += "\"swSec\":" + String(swSeconds) + ",\"swRun\":" + String(swRunning ? "true" : "false") + ",";
  j += "\"chessMin\":" + String(chessSetMinutes) + ",\"chessW\":" + String(chessWhiteSec) + ",\"chessB\":" + String(chessBlackSec) + ",\"chessTurn\":" + String(chessTurn) + ",\"chessRun\":" + String(chessRunning ? "true" : "false") + ",\"chessUp\":" + String(chessTimeUp ? "true" : "false") + ",";
  j += "\"eggMin\":" + String(eggSetMinutes) + ",\"eggSec\":" + String(eggSecondsLeft) + ",\"eggRun\":" + String(eggRunning ? "true" : "false") + ",";
  j += "\"breathRun\":" + String(breathRunning ? "true" : "false") + ",\"breathTick\":" + String(breathTick) + ",";
  j += "\"cVals\":["; for (int i = 0; i < MAX_CUSTOM_APPS; i++) { if (i > 0) j += ","; j += String(custVal[i]); } j += "],";
  j += "\"cRuns\":["; for (int i = 0; i < MAX_CUSTOM_APPS; i++) { if (i > 0) j += ","; j += String(custRun[i] ? "true" : "false"); } j += "],";
  j += "\"sVals\":["; for (int i = 0; i < MAX_CODE_PILLS; i++)  { if (i > 0) j += ","; j += String(uCodeVal[i]); } j += "],";
  j += "\"sRuns\":["; for (int i = 0; i < MAX_CODE_PILLS; i++)  { if (i > 0) j += ","; j += String(uCodeRun[i] ? "true" : "false"); } j += "],";
  j += "\"sndSeq\":" + String(sndSeq) + ",\"lastSnd\":" + String(lastSnd) + "}";
  reply(200, "application/json", j);
}

// ================= SETUP & LOOP =================
void setup() {
  Serial.begin(115200);
  uint64_t mac = ESP.getEfuseMac();
  char idBuf[8]; sprintf(idBuf, "%06X", (uint32_t)(mac & 0xFFFFFF));
  devId = String(idBuf);

  wavBuf         = (uint8_t*)malloc(MAX_WAV_BYTES);
  lowerBuf       = (uint16_t*)heap_caps_malloc(128 * 80 * sizeof(uint16_t), MALLOC_CAP_DMA);
  animBufU       = (uint16_t*)malloc(MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
  animBufL       = (uint16_t*)malloc(MAX_ANIM_FRAMES * 576 * sizeof(uint16_t));
  activeCharPack = (CharPack*)malloc(sizeof(CharPack));

  if (LittleFS.begin(true)) loadFromFS(); else seedDefaults();

  pinMode(ENC_A, INPUT_PULLUP); pinMode(ENC_B, INPUT_PULLUP); pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(LDR_PIN, INPUT); pinMode(GYRO_POT_PIN, INPUT);
  analogReadResolution(12); smoothedLDR = analogRead(LDR_PIN);

  long potSum = 0; for (int i = 0; i < 8; i++) potSum += analogRead(GYRO_POT_PIN);
  smoothedPot = potSum / 8.0f;
  currentTiltAngle = map(constrain((int)smoothedPot, 160, 3930), 160, 3930, -90, 90);
  lastTiltSoundAngle = currentTiltAngle;
  lastPotZone = (currentTiltAngle < -45) ? 1 : (currentTiltAngle > 45 ? 2 : 0);

  xTaskCreatePinnedToCore(encoderTask, "EncTask", 2048, NULL, 2, NULL, 0);
  setupBacklightPWM(); setBacklightPWM(200);
  setupAudioAndVibePWM();

  tft.init(); tft2.init();
  tft2.setGeom(calStore.scr[1].geom);
  applyHwPanelCal(0); applyHwPanelCal(1);

  spr1.setColorDepth(16); spr1.createSprite(240, 80); spr1.fillScreen(0xF800);
  spr1BigEndian = (((uint16_t*)spr1.getBuffer())[0] == 0x00F8);

  setOrientation(lastPotZone);
  tft.fillScreen(ST77XX_BLACK); tft2.fillScreen(ST77XX_BLACK);

  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASS);
  int tries = 0; while (WiFi.status() != WL_CONNECTED && tries < 20) { delay(400); tries++; }
  String ipDisplay;
  if (WiFi.status() == WL_CONNECTED) { ipDisplay = WiFi.localIP().toString(); configTime(3 * 3600, 0, "pool.ntp.org", "time.google.com"); ntpEnabled = true; }
  else { WiFi.mode(WIFI_AP); WiFi.softAP("SmartClock-Proto", "12345678"); ipDisplay = WiFi.softAPIP().toString(); }
  MDNS.begin("smartclock");

  tft.setTextColor(0xFD20); tft.setTextSize(2); tft.setCursor(32, 80); tft.print(devName);
  tft.setTextColor(0x07FF); tft.setCursor(42, 120); tft.print(ipDisplay);
  tft2.setTextColor(0xFD20); tft2.setTextSize(1); tft2.setCursor(18, 65); tft2.print("LOWER DMA OK");
  tft2.setTextColor(0x07FF); tft2.setCursor(18, 85); tft2.print(ipDisplay);
  delay(2000);

  server.on("/", handleRoot); server.on("/ping", handlePing); server.on("/set_name", HTTP_POST, handleSetName);
  server.on("/cmd", handleCmd); server.on("/status", handleStatus); server.on("/get_studio", handleGetStudio);
  server.on("/set_cal", HTTP_POST, handleSetCal); server.on("/save_cal_img", HTTP_POST, handleSaveCalImg);
  server.on("/save_photo", HTTP_POST, handleSavePhoto); server.on("/del_photo", handleDelPhoto); server.on("/get_photo", handleGetPhoto);
  server.on("/save_cpet_state", HTTP_POST, handleSaveCpetState); server.on("/get_cpet_state", handleGetCpetState); server.on("/del_cpet", handleDelCpet);
  server.on("/test_sfx", HTTP_POST, handleTestSfx); server.on("/save_sfx", HTTP_POST, handleSaveSfx);
  server.on("/test_vibe", HTTP_POST, handleTestVibe); server.on("/save_vibe", HTTP_POST, handleSaveVibe);
  server.on("/save_wav", HTTP_POST, handleSaveWav);
  server.on("/save_app", HTTP_POST, handleSaveApp); server.on("/del_app", handleDelApp);
  server.on("/save_code", HTTP_POST, handleSaveCode); server.on("/del_code", handleDelCode);
  server.on("/get_anim", handleGetAnim); server.on("/save_anim", HTTP_POST, handleSaveAnim); server.on("/del_anim", handleDelAnim);
  server.onNotFound([]() { if (server.method() == HTTP_OPTIONS) { sendCORS(); server.send(204, "text/plain", ""); } else reply(404, "text/plain", "Not found"); });
  server.begin();

  drawUpperUI(); drawLowerUI();
  needsFullRedraw = false; lowerNeedsFullRedraw = false;
  lastSecondTick = millis(); petZoneEnteredMs = millis();
}

void loop() {
  server.handleClient();
  updateAudioAndVibe();

  if (millis() - lastLdrReadTime >= 80) {
    lastLdrReadTime = millis();
    smoothedLDR = (smoothedLDR * 0.85f) + (analogRead(LDR_PIN) * 0.15f);
    if (autoBrightness && screenOn) {
      currentBrightness = map(constrain((int)smoothedLDR, LDR_DARK_VAL, LDR_BRIGHT_VAL), LDR_DARK_VAL, LDR_BRIGHT_VAL, 20, 255);
      setBacklightPWM(currentBrightness);
    }
  }

  if (millis() - lastPotReadTime >= 35) {
    lastPotReadTime = millis();
    long sum = 0; for (int i = 0; i < 8; i++) sum += analogRead(GYRO_POT_PIN);
    smoothedPot = (smoothedPot * 0.72f) + ((sum / 8.0f) * 0.28f);
    int newAngle = map(constrain((int)smoothedPot, 160, 3930), 160, 3930, -90, 90);
    if (abs(newAngle - currentTiltAngle) >= 3) {
      currentTiltAngle = newAngle;
      if (abs(currentTiltAngle - lastTiltSoundAngle) >= 15) { lastTiltSoundAngle = currentTiltAngle; playSound(4, true); }
      int zone = lastPotZone;
      if (currentTiltAngle < -48) zone = 1;
      else if (currentTiltAngle > -40 && currentTiltAngle < 40) zone = 0;
      else if (currentTiltAngle > 48) zone = 2;
      if (zone != lastPotZone) { lastPotZone = zone; setOrientation(zone); flushDraw(); }
    }
  }

  bool btn = digitalRead(BTN_PIN);
  if (lastBtnReading == HIGH && btn == LOW) { btnPressTime = millis(); holdTriggered = false; volChangedWhileHeld = false; }

  int notches = 0;
  portENTER_CRITICAL(&encMux);
  if (pendingNotches != 0) { notches = pendingNotches; pendingNotches = 0; }
  portEXIT_CRITICAL(&encMux);
  if (notches != 0) {
    int dir = (notches > 0) ? 1 : -1;
    unsigned long now = millis();
    if (dir == lastScrollDir || (now - lastScrollTime > 150)) {
      lastScrollDir = dir; lastScrollTime = now;
      if (btn == LOW) {
        volChangedWhileHeld = true; holdTriggered = true; btnPressTime = now;
        masterVol = constrain(masterVol + dir * 10, 0, 100);
        playSound(1, true);
        if (!screenOn) { screenOn = true; setBacklightPWM(currentBrightness); }
        volOsdActive = true; volOsdUntil = now + 1400;
        drawUpperUI();
      } else { wheelTurn(dir); flushDraw(); }
    }
  }

  if (btn == LOW && !holdTriggered && !volChangedWhileHeld && millis() - btnPressTime >= 1500) {
    holdTriggered = true; wheelHold(); flushDraw();
  } else if (lastBtnReading == LOW && btn == HIGH) {
    if (volChangedWhileHeld) saveVolFS();
    else if (!holdTriggered && millis() - btnPressTime >= 40) { wheelClick(); flushDraw(); }
  }
  lastBtnReading = btn;

  if (volOsdActive && millis() >= volOsdUntil) { volOsdActive = false; drawUpperUI(); }

  uint8_t up = activeUpperPill();
  uint8_t lp = activeLowerPill();

  if (screenOn && calPattern == 0 && !volOsdActive && up >= 27 && up <= 32) {
    unsigned long prevT = lastPetFrameMs;
    updateCharPhysics();
    if (lastPetFrameMs != prevT) {
      drawUpperUI();
      if (lp == 21) drawLowerUI();
    }
  }

  if (screenOn && calPattern == 0 && !volOsdActive && up >= 18 && up < 24 && (up - 18) < animIdx.count && upAnimPlaying) {
    int ai = up - 18; unsigned long iv = 1000 / max(1, (int)animIdx.items[ai].fps);
    if (millis() - lastUpAnimTick >= iv) { lastUpAnimTick = millis(); upAnimFrame = (upAnimFrame + 1) % max(1, (int)animIdx.items[ai].len); drawUpperUI(); }
  }

  if (screenOn && calPattern == 0 && (lp >= 6 && lp != 21)) {
    int fps = (lp >= 8 && lp < 14 && (lp - 8) < animIdx.count) ? max(1, (int)animIdx.items[lp - 8].fps) : 4;
    if (millis() - lastLoAnimTick >= (unsigned long)(1000 / fps)) { lastLoAnimTick = millis(); loAnimFrame++; drawLowerUI(); }
  }

  if (millis() - lastSecondTick >= 1000) {
    lastSecondTick += 1000;
    struct tm ti;
    if (ntpEnabled && getLocalTime(&ti, 10)) { clockHour = ti.tm_hour; clockMin = ti.tm_min; clockSec = ti.tm_sec; clockDow = ti.tm_wday; clockDate = ti.tm_mday; }
    else { if (++clockSec >= 60) { clockSec = 0; if (++clockMin >= 60) { clockMin = 0; clockHour = (clockHour + 1) % 24; } } }

    if (pomoRunning && pomoSecondsLeft > 0 && --pomoSecondsLeft == 0) {
      pomoRunning = false; pomoIsBreak = !pomoIsBreak;
      pomoSecondsLeft = (pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60;
      playSound(3);
    }
    if (swRunning) swSeconds++;
    if (chessRunning && !chessTimeUp) {
      if (chessTurn == 0 && chessWhiteSec > 0) chessWhiteSec--; else if (chessTurn == 1 && chessBlackSec > 0) chessBlackSec--;
      if (chessWhiteSec == 0 || chessBlackSec == 0) { chessRunning = false; chessTimeUp = true; playSound(3); }
    }
    if (eggRunning && eggSecondsLeft > 0 && --eggSecondsLeft == 0) { eggRunning = false; playSound(3); }
    if (up == 7 && breathRunning) breathTick = (breathTick + 1) % 16;

    for (int i = 0; i < store.count; i++) {
      if (store.apps[i].type == 0 && custRun[i] && custVal[i] > 0 && --custVal[i] == 0) { custRun[i] = false; playSound(3); }
    }
    tickCodePills();

    if (screenOn) { drawUpperUI(); drawLowerUI(); }
    needsFullRedraw = false; needsPartialRedraw = false; lowerNeedsFullRedraw = false;
  }
}