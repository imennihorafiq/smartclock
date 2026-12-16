#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <SPI.h>
#include <FS.h>
#include <LittleFS.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Adafruit_ST7735.h>
#include "esp_timer.h"
#include <time.h>
#include <math.h>

// ================= USER WIFI SETTINGS =================
const char* WIFI_SSID = "Praxadnoy_2.4_2.4GHz";
const char* WIFI_PASS = "bratgoturbaxdauzundu";

// ================= UPPER SCREEN (1.3" 240x240 ST7789 on VSPI) =================
// SCL->18, SDA->23, RES->16, DC->17, BLK->5, VCC->3V3
#define TFT_RES   16
#define TFT_DC    17
#define TFT_BLK   5

// ================= LOWER SCREEN (1.8" 128x160 ST7735S on HSPI) =================
// SCL->14, SDA->13, CS->15, DC->2, RES->4, BLK->3V3, VCC->5V (if 662K reg) or 3V3
#define TFT2_SCK  14
#define TFT2_MOSI 13
#define TFT2_CS   15
#define TFT2_DC   2
#define TFT2_RES  4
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

// Forces ST7735 initR() to run at 8 MHz instead of 32 MHz on jumper wires
class SafeST7735 : public Adafruit_ST7735 {
public:
  using Adafruit_ST7735::Adafruit_ST7735;
  void begin(uint32_t freq = 0) override {
    Adafruit_ST7735::begin(freq ? freq : 8000000);
  }
};

Adafruit_ST7789 tft = Adafruit_ST7789(-1, TFT_DC, TFT_RES);
SPIClass hspi(HSPI);
SafeST7735 tft2 = SafeST7735(&hspi, TFT2_CS, TFT2_DC, TFT2_RES);
WebServer server(80);

char devName[17] = "MY SMARTCLOCK";
String devId = "";

bool isMuted = false;
int masterVol = 80;
bool vibeEnabled = true;
int masterVibe = 100;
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

void setupBacklightPWM() {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(TFT_BLK, 5000, 8);
  #else
    ledcSetup(0, 5000, 8);
    ledcAttachPin(TFT_BLK, 0);
  #endif
}

void setBacklightPWM(uint8_t duty) {
  #if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(TFT_BLK, duty);
  #else
    ledcWrite(0, duty);
  #endif
}

// ================= 1ms DEBOUNCED ENCODER TASK =================
portMUX_TYPE encMux = portMUX_INITIALIZER_UNLOCKED;
volatile int pendingNotches = 0;
const int8_t ENC_STATES[16] = { 0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0 };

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

int lastScrollDir = 0;
unsigned long lastScrollTime = 0;
bool lastBtnReading = HIGH, holdTriggered = false;
unsigned long btnPressTime = 0;

// ================= AUDIO & HAPTIC ENGINES =================
#define MAX_SFX_STEPS 36
#define MAX_VIBE_STEPS 16
#define MAX_WAV_BYTES 16000

struct ToneStep { uint16_t freq; uint8_t duty; uint16_t ms; };
struct SfxSlot  { char name[15]; uint8_t mode; uint8_t count; ToneStep steps[MAX_SFX_STEPS]; };
struct SfxStore { uint8_t magic; SfxSlot slots[4]; };

struct VibeStep  { uint8_t pwr; uint16_t ms; };
struct VibeSlot  { char name[15]; uint8_t count; VibeStep steps[MAX_VIBE_STEPS]; };
struct VibeStore { uint8_t magic; uint8_t enabled; uint8_t strength; VibeSlot slots[4]; };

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

uint8_t wavBuf[MAX_WAV_BYTES];
int loadedWavSlot = -1;
uint32_t loadedWavLen = 0;
esp_timer_handle_t pcmTimer = nullptr;
volatile uint32_t pcmPos = 0;
volatile bool pcmPlaying = false;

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
  if (!pcmPlaying) return;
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
    ledcAttach(SPEAKER_PIN, 2000, 10);
    ledcWrite(SPEAKER_PIN, 0);
    ledcAttach(VIBE_PIN, 1000, 8);
    ledcWrite(VIBE_PIN, 0);
  #else
    ledcSetup(2, 2000, 10);
    ledcAttachPin(SPEAKER_PIN, 2);
    ledcWrite(2, 0);
    ledcSetup(4, 1000, 8);
    ledcAttachPin(VIBE_PIN, 4);
    ledcWrite(4, 0);
  #endif
  esp_timer_create_args_t targs = {};
  targs.callback = &pcmTimerCb;
  targs.name = "pcm";
  esp_timer_create(&targs, &pcmTimer);
}

void stopAllAudio() {
  activeSlotIdx = -1;
  activeIsPreview = false;
  pcmPlaying = false;
  if (pcmTimer && esp_timer_is_active(pcmTimer)) esp_timer_stop(pcmTimer);
  setSpeakerPWM(0, 0);
}

String wavFilePath(int idx) { return "/wav_" + String(idx) + ".pcm"; }

bool loadWavSlotFS(int idx) {
  if (idx < 0 || idx > 3) return false;
  if (loadedWavSlot == idx && loadedWavLen > 0) return true;
  File f = LittleFS.open(wavFilePath(idx), "r");
  if (f && f.size() > 0 && f.size() <= MAX_WAV_BYTES) {
    loadedWavLen = f.size();
    f.read(wavBuf, loadedWavLen);
    f.close();
    loadedWavSlot = idx;
    return true;
  }
  if (f) f.close();
  return false;
}

void saveSfxFS()  { File f = LittleFS.open("/sfx2.dat", "w"); if (f) { f.write((uint8_t*)&sfxStore, sizeof(sfxStore)); f.close(); } }
void saveVibeFS() { vibeStore.enabled = vibeEnabled ? 1 : 0; vibeStore.strength = masterVibe; File f = LittleFS.open("/vibe.dat", "w"); if (f) { f.write((uint8_t*)&vibeStore, sizeof(vibeStore)); f.close(); } }
void saveVolFS()  { File f = LittleFS.open("/vol.dat", "w");  if (f) { f.write((uint8_t)masterVol); f.close(); } }
void loadVolFS()  { if (LittleFS.exists("/vol.dat")) { File f = LittleFS.open("/vol.dat", "r"); if (f && f.size() == 1) masterVol = constrain(f.read(), 0, 100); if (f) f.close(); } }
void saveNameFS() { File f = LittleFS.open("/name.dat", "w"); if (f) { f.print(devName); f.close(); } }
void loadNameFS() { if (LittleFS.exists("/name.dat")) { File f = LittleFS.open("/name.dat", "r"); if (f) { size_t n = f.readBytes(devName, 16); devName[n] = 0; f.close(); } } }

void seedDefaultSfx() {
  sfxStore.magic = 0xF2;
  memset(sfxStore.slots, 0, sizeof(sfxStore.slots));
  strcpy(sfxStore.slots[0].name, "Bassy Thock");
  sfxStore.slots[0].mode = 0; sfxStore.slots[0].count = 2;
  sfxStore.slots[0].steps[0] = {420, 110, 2};
  sfxStore.slots[0].steps[1] = {145, 128, 3};

  strcpy(sfxStore.slots[1].name, "2-Stage Switch");
  sfxStore.slots[1].mode = 0; sfxStore.slots[1].count = 3;
  sfxStore.slots[1].steps[0] = {180, 128, 6};
  sfxStore.slots[1].steps[1] = {0,   0,   4};
  sfxStore.slots[1].steps[2] = {340, 115, 5};

  strcpy(sfxStore.slots[2].name, "Warm Marimba");
  sfxStore.slots[2].mode = 0; sfxStore.slots[2].count = 9;
  ToneStep alm[9] = {{262,125,75},{330,125,75},{392,125,75},{523,128,130},{0,0,65},{262,125,75},{330,125,75},{392,125,75},{523,128,190}};
  memcpy(sfxStore.slots[2].steps, alm, sizeof(alm));

  strcpy(sfxStore.slots[3].name, "Tilt Tick");
  sfxStore.slots[3].mode = 0; sfxStore.slots[3].count = 2;
  sfxStore.slots[3].steps[0] = {380, 95, 2};
  sfxStore.slots[3].steps[1] = {135, 115, 3};
  saveSfxFS();
}

void seedDefaultVibe() {
  vibeStore.magic = 0x71;
  vibeEnabled = true;
  masterVibe = 100;
  memset(vibeStore.slots, 0, sizeof(vibeStore.slots));

  strcpy(vibeStore.slots[0].name, "iPod Click");
  vibeStore.slots[0].count = 1;
  vibeStore.slots[0].steps[0] = {220, 16};

  strcpy(vibeStore.slots[1].name, "2-Stage Tap");
  vibeStore.slots[1].count = 3;
  vibeStore.slots[1].steps[0] = {255, 18};
  vibeStore.slots[1].steps[1] = {0,   22};
  vibeStore.slots[1].steps[2] = {170, 12};

  strcpy(vibeStore.slots[2].name, "Triple Alert");
  vibeStore.slots[2].count = 5;
  vibeStore.slots[2].steps[0] = {255, 160};
  vibeStore.slots[2].steps[1] = {0,   90};
  vibeStore.slots[2].steps[2] = {255, 160};
  vibeStore.slots[2].steps[3] = {0,   90};
  vibeStore.slots[2].steps[4] = {255, 220};

  strcpy(vibeStore.slots[3].name, "Soft Ratchet");
  vibeStore.slots[3].count = 1;
  vibeStore.slots[3].steps[0] = {180, 13};
  saveVibeFS();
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
    vibeIsPreview = usePreview;
    activeVibeIdx = usePreview ? 0 : constrain(slotIdx, 0, 3);
    vibeStep = 0;
    vibeStepStart = millis();
    setVibePWM(vs->steps[0].pwr);
  }
}

void triggerSfx(int slotIdx, bool usePreview, int trackNum, bool isShortTick = false) {
  if (isMuted || masterVol == 0) return;
  if (isShortTick) {
    unsigned long minGap = (trackNum == 4) ? 45 : 12;
    if (millis() - lastTickAudioTime < minGap) return;
    lastTickAudioTime = millis();
  }
  lastSnd = trackNum;
  sndSeq++;
  stopAllAudio();
  const SfxSlot* sl = usePreview ? &previewSlot : &sfxStore.slots[constrain(slotIdx, 0, 3)];
  if (!usePreview && sl->mode == 1 && loadWavSlotFS(slotIdx)) {
    #if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcChangeFrequency(SPEAKER_PIN, 40000, 10);
    #else
      ledcChangeFrequency(2, 40000, 10);
    #endif
    pcmPos = 0;
    pcmPlaying = true;
    esp_timer_start_periodic(pcmTimer, 125);
  } else if (sl->count > 0) {
    activeIsPreview = usePreview;
    activeSlotIdx = usePreview ? 0 : constrain(slotIdx, 0, 3);
    sfxStep = 0;
    sfxStepStart = millis();
    setSpeakerPWM(sl->steps[0].freq, sl->steps[0].duty);
  }
}

void playSound(int trackNum, bool isShortTick = false) {
  int idx = constrain(trackNum - 1, 0, 3);
  triggerVibe(idx, false, trackNum, isShortTick);
  triggerSfx(idx, false, trackNum, isShortTick);
}

void updateAudioAndVibe() {
  if (pcmTimer && !pcmPlaying && esp_timer_is_active(pcmTimer)) {
    esp_timer_stop(pcmTimer);
    setSpeakerPWM(0, 0);
  }
  if (activeSlotIdx >= 0) {
    const SfxSlot* sl = activeIsPreview ? &previewSlot : &sfxStore.slots[activeSlotIdx];
    if (millis() - sfxStepStart >= sl->steps[sfxStep].ms) {
      sfxStep++;
      if (sfxStep >= sl->count || sfxStep >= MAX_SFX_STEPS) {
        setSpeakerPWM(0, 0);
        activeSlotIdx = -1;
      } else {
        sfxStepStart = millis();
        setSpeakerPWM(sl->steps[sfxStep].freq, sl->steps[sfxStep].duty);
      }
    }
  }
  if (activeVibeIdx >= 0) {
    const VibeSlot* vs = vibeIsPreview ? &vibePreview : &vibeStore.slots[activeVibeIdx];
    if (millis() - vibeStepStart >= vs->steps[vibeStep].ms) {
      vibeStep++;
      if (vibeStep >= vs->count || vibeStep >= MAX_VIBE_STEPS) {
        setVibePWM(0);
        activeVibeIdx = -1;
      } else {
        vibeStepStart = millis();
        setVibePWM(vs->steps[vibeStep].pwr);
      }
    }
  }
}

// ================= STORAGE STRUCTURES =================
#define MAX_CUSTOM_APPS 6
#define MAX_SAVED_ANIMS 6
#define MAX_ANIM_FRAMES 8
#define MAX_CODE_PILLS  4
#define MAX_CODE_LEN    650

struct CustomApp { char name[13]; uint8_t type; uint8_t target; uint8_t colorIdx; };
struct AppStore  { uint8_t magic; uint8_t count; CustomApp apps[MAX_CUSTOM_APPS]; };
struct LayoutConfig { uint8_t magic; uint8_t upper[3]; uint8_t lower[3]; };
struct AnimMeta  { char name[13]; uint8_t target; uint8_t len; uint8_t fps; uint8_t partner; };
struct AnimIndex { uint8_t magic; uint8_t count; AnimMeta items[MAX_SAVED_ANIMS]; };
struct CodeMeta  { uint8_t magic; uint8_t count; char names[MAX_CODE_PILLS][13]; uint8_t partners[MAX_CODE_PILLS]; };

AppStore store;
LayoutConfig layout;
AnimIndex animIdx;
CodeMeta uCodeMeta, lCodeMeta;

char uScripts[MAX_CODE_PILLS][MAX_CODE_LEN];
char lScripts[MAX_CODE_PILLS][MAX_CODE_LEN];
int  uCodeVal[MAX_CODE_PILLS] = {1, 1, 0, 0};
bool uCodeRun[MAX_CODE_PILLS] = {false};
int  prevHandX[4] = {120, 120, 120, 120};
int  prevHandY[4] = {120, 120, 120, 120};

uint16_t animBuf[MAX_ANIM_FRAMES][576];
int loadedAnimSlot = -1, upAnimFrame = 0, prevUpAnimFrame = -1, loAnimFrame = 0;
unsigned long lastUpAnimTick = 0, lastLoAnimTick = 0;
bool upAnimPlaying = true;
int custVal[MAX_CUSTOM_APPS] = {0};
bool custRun[MAX_CUSTOM_APPS] = {false};

uint16_t matBuf[32][32], prevMatBuf[32][32];
bool lowerNeedsFullRedraw = true;

const uint16_t PIX_PALETTE[8] = { 0x0000, 0xFFFF, 0xFD20, 0x07FF, 0xF81F, 0x07E0, 0xF800, 0xFFE0 };
const uint16_t ACCENT_COLORS[5] = { 0xFD20, 0x07FF, 0xF81F, 0x07E0, 0xFFE0 };
const uint8_t FONT_5X7[11][7] = {
  {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{31,2,4,2,1,17,14},{2,6,10,18,31,2,2},
  {31,16,30,1,1,17,14},{6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,2,12},{0,2,2,0,2,2,0}
};

void resetCustomRuntime(int i) {
  if (i >= 0 && i < MAX_CUSTOM_APPS) {
    custRun[i] = false;
    custVal[i] = (store.apps[i].type == 0) ? store.apps[i].target * 60 : 0;
  }
}

void parseScriptMeta(const char* src, char* outName, uint8_t* outPartner, int* outVal, bool* outRun) {
  if (outRun) *outRun = false;
  if (outVal) *outVal = 1;
  if (outPartner) *outPartner = 255;
  strcpy(outName, "CODE PILL");
  String s = String(src);
  int pos = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos);
    if (nl < 0) nl = s.length();
    String line = s.substring(pos, nl);
    line.trim();
    pos = nl + 1;
    if (line.startsWith("@name ")) line.substring(6).toCharArray(outName, 13);
    else if (outPartner && line.startsWith("@pair ")) *outPartner = constrain(line.substring(6).toInt(), 0, 255);
    else if (outVal && line.startsWith("@wheel VAL ")) { int sp = line.indexOf(' ', 11); if (sp > 11) *outVal = line.substring(11, sp).toInt(); }
    else if (outVal && line.startsWith("@wheel MIN ")) { int sp = line.indexOf(' ', 11); if (sp > 11) *outVal = line.substring(11, sp).toInt() * 60; }
  }
}

String animFilePath(int i)         { return "/anim_" + String(i) + ".bin"; }
String scriptPath(char scr, int i) { return (scr == 'u' ? "/uscript_" : "/lscript_") + String(i) + ".txt"; }
void saveAppsFS()     { File f = LittleFS.open("/apps.dat", "w");      if (f) { f.write((uint8_t*)&store, sizeof(store)); f.close(); } }
void saveLayoutFS()   { File f = LittleFS.open("/layout.dat", "w");    if (f) { f.write((uint8_t*)&layout, sizeof(layout)); f.close(); } }
void saveAnimIdxFS()  { File f = LittleFS.open("/anim_idx3.dat", "w"); if (f) { f.write((uint8_t*)&animIdx, sizeof(animIdx)); f.close(); } }
void saveCodeMetaFS(char scr) { File f = LittleFS.open(scr == 'u' ? "/ucode_idx2.dat" : "/lcode_idx2.dat", "w"); if (f) { f.write((uint8_t*)(scr == 'u' ? &uCodeMeta : &lCodeMeta), sizeof(CodeMeta)); f.close(); } }
void saveScriptFS(char scr, int i) { File f = LittleFS.open(scriptPath(scr, i), "w"); if (f) { f.print(scr == 'u' ? uScripts[i] : lScripts[i]); f.close(); } }
void saveAnimSlotFS(int idx) { if (idx < 0 || idx >= MAX_SAVED_ANIMS) return; File f = LittleFS.open(animFilePath(idx), "w"); if (f) { f.write((uint8_t*)animBuf, sizeof(animBuf)); f.close(); } loadedAnimSlot = idx; }
bool loadAnimSlotFS(int idx) {
  if (idx < 0 || idx >= animIdx.count) return false;
  if (loadedAnimSlot == idx) return true;
  File f = LittleFS.open(animFilePath(idx), "r");
  if (f && f.size() == sizeof(animBuf)) { f.read((uint8_t*)animBuf, sizeof(animBuf)); f.close(); loadedAnimSlot = idx; return true; }
  if (f) f.close();
  return false;
}

void seedCodeDefaults() {
  uCodeMeta.magic = 0xE3; uCodeMeta.count = 2;
  lCodeMeta.magic = 0xE3; lCodeMeta.count = 1;
  memset(uScripts, 0, sizeof(uScripts));
  memset(lScripts, 0, sizeof(lScripts));

  const char* uDaytona = "@name DAYTONA\n@pair 0\nTICKS 120 120 112 118 60 #a1a1aa\nCAPSULES 120 120 102 #ffffff\nCROWN 120 26 #ffffff\nTEXT 120 40 1 #ffffff \"ROLEX\"\nTEXT 120 50 1 #9ca3af \"OYSTER PERPETUAL\"\nSUBDIAL 68 108 32 #ffffff\nBOLT 68 122 #ffffff\nTEXT 68 95 1 #ffffff \"{BRIGHT}\"\nSUBDIAL 172 108 32 #ffffff\nTEXT 172 93 1 #ffffff \"1000\"\nLINE 156 105 188 105 #ffffff\nTEXT 172 109 1 #ffffff \"62\"\nHEART 172 124 #ffffff\nTEXT 120 129 1 #ef4444 \"DAYTONA\"\nDAYDIAL 120 168 32 #ffffff\nDATEBOX 164 156 24 18 #ffffff\nTHICKHAND HH 52 5 #d4d4d8\nTHICKHAND MM 84 4 #ffffff\nHAND SS 96 #ef4444\n";
  strncpy(uScripts[0], uDaytona, MAX_CODE_LEN - 1);
  parseScriptMeta(uScripts[0], uCodeMeta.names[0], &uCodeMeta.partners[0], &uCodeVal[0], &uCodeRun[0]);

  const char* uDice = "@name DICE ROLL\n@wheel VAL 1 6\n@click RANDOM 1 6\n@ring VAL 6 #f59e0b\nTEXT 120 48 2 #f59e0b \"DICE\"\nRECT 84 82 72 72 #ffffff\nTEXT 120 100 5 #06b6d4 \"{VAL}\"\nTEXT 120 172 1 #9ca3af \"CLICK TO ROLL\"\n";
  strncpy(uScripts[1], uDice, MAX_CODE_LEN - 1);
  parseScriptMeta(uScripts[1], uCodeMeta.names[1], &uCodeMeta.partners[1], &uCodeVal[1], &uCodeRun[1]);

  const char* lCode = "@name NEON TIME\nFILL #050510\nDIGITS 3 3 TIME #06b6d4\nBAR SS 60 #ec4899\n";
  strncpy(lScripts[0], lCode, MAX_CODE_LEN - 1);
  parseScriptMeta(lScripts[0], lCodeMeta.names[0], &lCodeMeta.partners[0], nullptr, nullptr);

  saveCodeMetaFS('u'); saveScriptFS('u', 0); saveScriptFS('u', 1);
  saveCodeMetaFS('l'); saveScriptFS('l', 0);
}

void seedDefaults() {
  store.magic = 0xA6; store.count = 2;
  strcpy(store.apps[0].name, "STUDY GOAL"); store.apps[0].type = 1; store.apps[0].target = 6; store.apps[0].colorIdx = 5;
  strcpy(store.apps[1].name, "TEA 4M");     store.apps[1].type = 0; store.apps[1].target = 4; store.apps[1].colorIdx = 2;

  layout.magic = 0xBA;
  layout.upper[0] = 14; layout.lower[0] = 0;
  layout.upper[1] = 3;  layout.lower[1] = 1;
  layout.upper[2] = 5;  layout.lower[2] = 2;

  animIdx.magic = 0xD3; animIdx.count = 2;
  strcpy(animIdx.items[0].name, "COFFEE"); animIdx.items[0].target = 0; animIdx.items[0].len = 4; animIdx.items[0].fps = 4; animIdx.items[0].partner = 255;
  strcpy(animIdx.items[1].name, "SMILEY"); animIdx.items[1].target = 1; animIdx.items[1].len = 2; animIdx.items[1].fps = 2; animIdx.items[1].partner = 255;
  saveAppsFS(); saveLayoutFS(); saveAnimIdxFS();

  memset(animBuf, 0, sizeof(animBuf));
  const char* cup[8] = {"00202000","00020200","01111100","01222110","01222101","01111110","00111100","02222220"};
  for (int f = 0; f < 4; f++) for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
    uint8_t px = cup[r][c] - '0';
    int sh = (r < 2 && (f % 2 == 1)) ? 1 : 0;
    if (px) animBuf[f][(12 + r) * 18 + (5 + c + sh)] = PIX_PALETTE[px];
  }
  saveAnimSlotFS(0);

  memset(animBuf, 0, sizeof(animBuf));
  for (int f = 0; f < 2; f++) {
    for (int y = 4; y < 20; y++) for (int x = 4; x < 20; x++) {
      int d = (x - 12) * (x - 12) + (y - 12) * (y - 12);
      if (d >= 48 && d <= 64) animBuf[f][y * 24 + x] = 0xFD20;
    }
    if (f == 0) { animBuf[f][9*24+9] = 0x07FF; animBuf[f][10*24+9] = 0x07FF; animBuf[f][9*24+14] = 0x07FF; animBuf[f][10*24+14] = 0x07FF; }
    else        { animBuf[f][10*24+8] = 0x07FF; animBuf[f][10*24+9] = 0x07FF; animBuf[f][10*24+14] = 0x07FF; animBuf[f][10*24+15] = 0x07FF; }
    for (int x = 9; x <= 14; x++) animBuf[f][((x == 9 || x == 14) ? 14 : 15) * 24 + x] = 0xFFFF;
  }
  saveAnimSlotFS(1);
  loadAnimSlotFS(0);
  seedCodeDefaults();
  seedDefaultSfx();
  seedDefaultVibe();
}

void loadFromFS() {
  bool okA = false, okL = false, okI = false, okCU = false, okCL = false, okS = false, okV = false;
  if (LittleFS.exists("/apps.dat"))       { File f = LittleFS.open("/apps.dat", "r");       if (f && f.size() == sizeof(store))    { f.read((uint8_t*)&store, sizeof(store)); okA = (store.magic == 0xA6); } if (f) f.close(); }
  if (LittleFS.exists("/layout.dat"))     { File f = LittleFS.open("/layout.dat", "r");     if (f && f.size() == sizeof(layout))   { f.read((uint8_t*)&layout, sizeof(layout)); okL = (layout.magic == 0xBA); } if (f) f.close(); }
  if (LittleFS.exists("/anim_idx3.dat"))  { File f = LittleFS.open("/anim_idx3.dat", "r");  if (f && f.size() == sizeof(animIdx))  { f.read((uint8_t*)&animIdx, sizeof(animIdx)); okI = (animIdx.magic == 0xD3); } if (f) f.close(); }
  if (LittleFS.exists("/ucode_idx2.dat")) { File f = LittleFS.open("/ucode_idx2.dat", "r"); if (f && f.size() == sizeof(uCodeMeta)){ f.read((uint8_t*)&uCodeMeta, sizeof(uCodeMeta)); okCU = (uCodeMeta.magic == 0xE3); } if (f) f.close(); }
  if (LittleFS.exists("/lcode_idx2.dat")) { File f = LittleFS.open("/lcode_idx2.dat", "r"); if (f && f.size() == sizeof(lCodeMeta)){ f.read((uint8_t*)&lCodeMeta, sizeof(lCodeMeta)); okCL = (lCodeMeta.magic == 0xE3); } if (f) f.close(); }
  if (LittleFS.exists("/sfx2.dat"))       { File f = LittleFS.open("/sfx2.dat", "r");       if (f && f.size() == sizeof(sfxStore)) { f.read((uint8_t*)&sfxStore, sizeof(sfxStore)); okS = (sfxStore.magic == 0xF2); } if (f) f.close(); }
  if (LittleFS.exists("/vibe.dat"))       { File f = LittleFS.open("/vibe.dat", "r");       if (f && f.size() == sizeof(vibeStore)){ f.read((uint8_t*)&vibeStore, sizeof(vibeStore)); okV = (vibeStore.magic == 0x71); } if (f) f.close(); }

  if (!okA || !okL || !okI) seedDefaults();
  else {
    loadAnimSlotFS(0);
    if (!okCU || !okCL) seedCodeDefaults();
    else {
      for (int i = 0; i < uCodeMeta.count && i < MAX_CODE_PILLS; i++) {
        File f = LittleFS.open(scriptPath('u', i), "r");
        if (f) { size_t n = f.readBytes(uScripts[i], MAX_CODE_LEN - 1); uScripts[i][n] = 0; f.close(); parseScriptMeta(uScripts[i], uCodeMeta.names[i], &uCodeMeta.partners[i], &uCodeVal[i], &uCodeRun[i]); }
      }
      for (int i = 0; i < lCodeMeta.count && i < MAX_CODE_PILLS; i++) {
        File f = LittleFS.open(scriptPath('l', i), "r");
        if (f) { size_t n = f.readBytes(lScripts[i], MAX_CODE_LEN - 1); lScripts[i][n] = 0; f.close(); parseScriptMeta(lScripts[i], lCodeMeta.names[i], &lCodeMeta.partners[i], nullptr, nullptr); }
      }
    }
    if (!okS) seedDefaultSfx();
    if (!okV) seedDefaultVibe();
    else { vibeEnabled = vibeStore.enabled != 0; masterVibe = constrain((int)vibeStore.strength, 0, 100); }
  }
  loadVolFS();
  loadNameFS();
  for (int i = 0; i < MAX_CUSTOM_APPS; i++) resetCustomRuntime(i);
}

// ================= DEVICE STATE =================
int currentOri = 0;
bool screenOn = true, needsFullRedraw = true, needsPartialRedraw = false;
int lastDrawnDots = -1, themeIdx = 0;

unsigned long lastSecondTick = 0;
int clockHour = 20, clockMin = 0, clockSec = 0, clockDow = 3, clockDate = 9;
bool ntpEnabled = false;
int prevSecX = 120, prevSecY = 120, prevMinX = 120, prevMinY = 120, prevHrX = 120, prevHrY = 120;

int pomoSetMinutes = 25, pomoBreakMinutes = 5, pomoSecondsLeft = 25 * 60;
bool pomoIsBreak = false, pomoRunning = false;
int swSeconds = 0; bool swRunning = false;
int chessSetMinutes = 5, chessWhiteSec = 300, chessBlackSec = 300, chessTurn = 0;
bool chessRunning = false, chessTimeUp = false;
int eggSetMinutes = 4, eggSecondsLeft = 240; bool eggRunning = false;
bool breathRunning = false; int breathTick = 0;

void setOrientation(int ori) {
  if (ori < 0 || ori > 2) return;
  currentOri = ori;
  tft.setRotation(currentOri == 0 ? 2 : (currentOri == 1 ? 3 : 1));
  int baseR2 = (currentOri == 0) ? 0 : (currentOri == 1 ? 1 : 3);
  tft2.setRotation((baseR2 + TFT2_ROT_OFFSET) % 4);
  if (layout.upper[currentOri] >= 18) { loadAnimSlotFS(layout.upper[currentOri] - 18); prevUpAnimFrame = -1; }
  else if (layout.lower[currentOri] >= 8 && layout.lower[currentOri] < 14) loadAnimSlotFS(layout.lower[currentOri] - 8);
  needsFullRedraw = true;
  lowerNeedsFullRedraw = true;
}

uint8_t activeUpperPill() { return layout.upper[currentOri]; }
uint8_t activeLowerPill() { return layout.lower[currentOri]; }

// ================= SMARTSCRIPT V2 =================
uint16_t parseHex565(String hx) {
  hx.trim();
  if (hx.startsWith("#")) hx = hx.substring(1);
  uint32_t v = strtoul(hx.c_str(), NULL, 16);
  return tft.color565((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

void drawThickHandTFT(int cx, int cy, float deg, int len, int w, uint16_t col) {
  float rad = (deg - 90.0f) * PI / 180.0f;
  int x2 = cx + cos(rad) * len, y2 = cy + sin(rad) * len;
  float px = -sin(rad), py = cos(rad);
  for (int off = -(w / 2); off <= (w / 2); off++) {
    tft.drawLine(cx + px * off, cy + py * off, x2 + px * off, y2 + py * off, col);
  }
  tft.drawLine(cx, cy, x2, y2, ST77XX_WHITE);
  tft.fillCircle(cx, cy, 5, col);
}

void handleCodePillInput(int idx, int kind, int dir) {
  if (idx < 0 || idx >= uCodeMeta.count) return;
  String s = String(uScripts[idx]);
  int pos = 0; bool handled = false;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length();
    String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (kind == 0 && line.startsWith("@wheel ")) {
      String r = line.substring(7);
      if (r.startsWith("VAL ")) {
        int sp = r.indexOf(' ', 4);
        uCodeVal[idx] = constrain(uCodeVal[idx] + dir, r.substring(4, sp).toInt(), r.substring(sp + 1).toInt());
        handled = true; needsPartialRedraw = true;
      } else if (r.startsWith("MIN ") && !uCodeRun[idx]) {
        int sp = r.indexOf(' ', 4);
        uCodeVal[idx] = constrain((uCodeVal[idx] / 60) + dir, r.substring(4, sp).toInt(), r.substring(sp + 1).toInt()) * 60;
        handled = true; needsPartialRedraw = true;
      }
    } else if (kind == 1 && line.startsWith("@click ")) {
      String r = line.substring(7);
      if (r == "TOGGLE") { uCodeRun[idx] = !uCodeRun[idx]; handled = true; needsPartialRedraw = true; }
      else if (r.startsWith("INC ")) {
        int sp = r.indexOf(' ', 4), mn = r.substring(4, sp).toInt(), mx = r.substring(sp + 1).toInt();
        uCodeVal[idx] = (uCodeVal[idx] < mx) ? uCodeVal[idx] + 1 : mn;
        handled = true; needsPartialRedraw = true;
      } else if (r.startsWith("RANDOM ")) {
        int sp = r.indexOf(' ', 7);
        uCodeVal[idx] = random(r.substring(7, sp).toInt(), r.substring(sp + 1).toInt() + 1);
        handled = true; needsPartialRedraw = true;
      }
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
      int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length();
      String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
      if (line.startsWith("@tick TIMER")) {
        int snd = line.length() > 12 ? line.substring(12).toInt() : 3;
        if (uCodeVal[idx] > 0) {
          uCodeVal[idx]--;
          if (activeUpperPill() == 14 + idx) needsPartialRedraw = true;
          if (uCodeVal[idx] == 0) { uCodeRun[idx] = false; if (snd > 0) playSound(snd); }
        }
      } else if (line.startsWith("@tick COUNTUP")) {
        uCodeVal[idx]++;
        if (activeUpperPill() == 14 + idx) needsPartialRedraw = true;
      }
    }
  }
}

void drawProgressDots(float progress, uint16_t activeColor, bool forceRedraw);

void drawCodePill(int idx, bool full) {
  if (idx < 0 || idx >= uCodeMeta.count) return;
  String s = String(uScripts[idx]);
  uint16_t ringCol = ACCENT_COLORS[themeIdx]; float ringProg = clockSec / 60.0f; bool hasRing = false;
  bool isComplexDial = (s.indexOf("THICKHAND") >= 0 || s.indexOf("SUBDIAL") >= 0);

  int pos = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length();
    String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (line.startsWith("@ring ")) {
      hasRing = true;
      int sp1 = line.indexOf(' ', 6), sp2 = line.indexOf(' ', sp1 + 1);
      if (sp1 > 6 && sp2 > sp1) {
        String src = line.substring(6, sp1);
        float mx = max(1.0f, line.substring(sp1 + 1, sp2).toFloat());
        ringCol = parseHex565(line.substring(sp2 + 1));
        ringProg = (src == "SS") ? clockSec / mx : (src == "VAL" ? uCodeVal[idx] / mx : uCodeVal[idx] / (mx * 60.0f));
      }
    }
  }
  if (full) {
    tft.fillScreen(ST77XX_BLACK);
    if (hasRing) { tft.drawCircle(120, 120, 118, 0x3186); tft.drawCircle(120, 120, 115, ringCol); }
    lastDrawnDots = -1;
    for (int i = 0; i < 4; i++) { prevHandX[i] = 120; prevHandY[i] = 120; }
  }
  if (hasRing) drawProgressDots(constrain(ringProg, 0.0f, 1.0f), ringCol, full);
  if (!full && isComplexDial) {
    tft.drawLine(120, 120, prevHandX[0], prevHandY[0], ST77XX_BLACK);
    if (clockSec == 0) { tft.fillCircle(120, 120, 86, ST77XX_BLACK); full = true; }
  }

  pos = 0; int handSlot = 0;
  while (pos < (int)s.length()) {
    int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length();
    String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
    if (line.length() == 0 || line.startsWith("@") || line.startsWith("#")) continue;
    if (line.startsWith("TEXT ")) {
      if (!full && isComplexDial && line.indexOf('{') < 0) continue;
      int q1 = line.indexOf('"'), q2 = line.lastIndexOf('"');
      if (q1 > 5 && q2 > q1) {
        String hdr = line.substring(5, q1); hdr.trim();
        String msg = line.substring(q1 + 1, q2);
        int s1 = hdr.indexOf(' '), s2 = hdr.indexOf(' ', s1 + 1), s3 = hdr.indexOf(' ', s2 + 1);
        if (s1 > 0 && s2 > s1 && s3 > s2) {
          int x = hdr.substring(0, s1).toInt(), y = hdr.substring(s1 + 1, s2).toInt();
          int sz = constrain(hdr.substring(s2 + 1, s3).toInt(), 1, 6);
          uint16_t col = parseHex565(hdr.substring(s3 + 1));
          char b2[6], bmm[8];
          sprintf(b2, "%02d", clockHour); msg.replace("{HH}", b2);
          sprintf(b2, "%02d", clockMin);  msg.replace("{MM}", b2);
          sprintf(b2, "%02d", clockSec);  msg.replace("{SS}", b2);
          sprintf(b2, "%02d", clockDate); msg.replace("{DATE}", b2);
          const char* days[] = {"SUN","MON","TUE","WED","THU","FRI","SAT"};
          msg.replace("{DOW}", days[clockDow % 7]);
          msg.replace("{VAL}", String(uCodeVal[idx]));
          sprintf(bmm, "%02d:%02d", uCodeVal[idx] / 60, uCodeVal[idx] % 60);
          msg.replace("{MMSS}", bmm);
          msg.replace("{STATE}", uCodeRun[idx] ? "RUNNING" : "PAUSED");
          msg.replace("{BRIGHT}", String(map(currentBrightness, 0, 255, 0, 100)));
          String pad = isComplexDial ? msg : (" " + msg + " ");
          tft.setTextSize(sz); tft.setTextColor(col, ST77XX_BLACK);
          tft.setCursor(x - (pad.length() * 3 * sz), y); tft.print(pad);
        }
      }
    } else if (line.startsWith("HAND ") && handSlot < 4) {
      int s1 = line.indexOf(' ', 5), s2 = line.indexOf(' ', s1 + 1);
      if (s1 > 5 && s2 > s1) {
        String tp = line.substring(5, s1); int len = line.substring(s1 + 1, s2).toInt();
        uint16_t col = parseHex565(line.substring(s2 + 1));
        tft.drawLine(120, 120, prevHandX[handSlot], prevHandY[handSlot], ST77XX_BLACK);
        float deg = (tp == "HH") ? ((clockHour % 12) + clockMin / 60.0f) * 30.0f : (tp == "MM" ? (clockMin + clockSec / 60.0f) * 6.0f : (tp == "SS" ? clockSec * 6.0f : (uCodeVal[idx] % 60) * 6.0f));
        float rad = (deg - 90.0f) * PI / 180.0f;
        prevHandX[handSlot] = 120 + cos(rad) * len; prevHandY[handSlot] = 120 + sin(rad) * len;
        tft.drawLine(120, 120, prevHandX[handSlot], prevHandY[handSlot], col);
        tft.fillCircle(120, 120, 4, col);
        handSlot++;
      }
    } else if (line.startsWith("THICKHAND ")) {
      int s1 = line.indexOf(' ', 10), s2 = line.indexOf(' ', s1 + 1), s3 = line.indexOf(' ', s2 + 1);
      if (s1 > 10 && s2 > s1 && s3 > s2) {
        String tp = line.substring(10, s1); int len = line.substring(s1 + 1, s2).toInt(), w = line.substring(s2 + 1, s3).toInt();
        uint16_t col = parseHex565(line.substring(s3 + 1));
        float deg = (tp == "HH") ? ((clockHour % 12) + clockMin / 60.0f) * 30.0f : ((clockMin + clockSec / 60.0f) * 6.0f);
        drawThickHandTFT(120, 120, deg, len, w, col);
      }
    } else if (full) {
      int nums[6], nCnt = 0; String colStr = "#ffffff";
      int sp = line.indexOf(' '); String cmd = line.substring(0, sp), args = line.substring(sp + 1);
      int cur = 0;
      while (cur < (int)args.length() && nCnt < 6) {
        int nx = args.indexOf(' ', cur); if (nx < 0) nx = args.length();
        String tok = args.substring(cur, nx); tok.trim();
        if (tok.startsWith("#")) { colStr = tok; break; }
        else if (tok.length() > 0) nums[nCnt++] = tok.toInt();
        cur = nx + 1;
      }
      uint16_t col = parseHex565(colStr);
      if (cmd == "CIRCLE" && nCnt >= 3) tft.drawCircle(nums[0], nums[1], nums[2], col);
      else if (cmd == "FILLCIRCLE" && nCnt >= 3) tft.fillCircle(nums[0], nums[1], nums[2], col);
      else if (cmd == "RECT" && nCnt >= 4) tft.drawRect(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "FILLRECT" && nCnt >= 4) tft.fillRect(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "LINE" && nCnt >= 4) tft.drawLine(nums[0], nums[1], nums[2], nums[3], col);
      else if (cmd == "TICKS" && nCnt >= 5) {
        for (int i = 0; i < nums[4]; i++) {
          float a = (i * (360.0f / nums[4]) - 90.0f) * PI / 180.0f;
          int r1 = (i % 5 == 0) ? nums[2] - 2 : nums[2];
          tft.drawLine(nums[0] + cos(a) * r1, nums[1] + sin(a) * r1, nums[0] + cos(a) * nums[3], nums[1] + sin(a) * nums[3], (i % 5 == 0) ? ST77XX_WHITE : col);
        }
      } else if (cmd == "CAPSULES" && nCnt >= 3) {
        for (int h = 1; h < 12; h++) { float a = (h * 30.0f - 90.0f) * PI / 180.0f; tft.fillCircle(nums[0] + cos(a) * nums[2], nums[1] + sin(a) * nums[2], 4, col); }
      } else if (cmd == "CROWN" && nCnt >= 2) {
        int cx = nums[0], cy = nums[1];
        tft.fillTriangle(cx-8, cy+6, cx-10, cy-4, cx-3, cy+4, col);
        tft.fillTriangle(cx-4, cy+6, cx, cy-7, cx+4, cy+6, col);
        tft.fillTriangle(cx+3, cy+4, cx+10, cy-4, cx+8, cy+6, col);
        tft.fillRect(cx-7, cy+5, 14, 3, col);
      } else if (cmd == "SUBDIAL" && nCnt >= 3) {
        int cx = nums[0], cy = nums[1], r = nums[2];
        tft.drawCircle(cx, cy, r, col); tft.drawCircle(cx, cy, r - 7, 0x7BEF);
        for (int k = 0; k < 8; k++) { float a = (k * 45.0f - 90.0f) * PI / 180.0f; tft.drawLine(cx + cos(a) * (r - 7), cy + sin(a) * (r - 7), cx + cos(a) * r, cy + sin(a) * r, 0x7BEF); }
      } else if (cmd == "DAYDIAL" && nCnt >= 3) {
        int cx = nums[0], cy = nums[1], r = nums[2];
        tft.drawCircle(cx, cy, r, col); tft.drawCircle(cx, cy, r - 9, 0x7BEF);
        for (int d = 0; d < 7; d++) { float a = (d * (360.0f / 7.0f) - 90.0f) * PI / 180.0f; tft.drawLine(cx + cos(a) * (r - 9), cy + sin(a) * (r - 9), cx + cos(a) * r, cy + sin(a) * r, 0x7BEF); }
        float da = (clockDow * (360.0f / 7.0f) - 90.0f) * PI / 180.0f;
        tft.drawLine(cx, cy, cx + cos(da) * (r - 11), cy + sin(da) * (r - 11), 0xF800);
        tft.fillCircle(cx, cy, 3, col);
      } else if (cmd == "DATEBOX" && nCnt >= 4) {
        tft.fillRoundRect(nums[0], nums[1], nums[2], nums[3], 3, ST77XX_BLACK);
        tft.drawRoundRect(nums[0], nums[1], nums[2], nums[3], 3, col);
        char db[4]; sprintf(db, "%02d", clockDate);
        tft.setTextSize(1); tft.setTextColor(col, ST77XX_BLACK); tft.setCursor(nums[0] + 7, nums[1] + 5); tft.print(db);
      } else if (cmd == "BOLT" && nCnt >= 2) {
        int bx = nums[0], by = nums[1];
        tft.drawLine(bx+1, by-4, bx-2, by, col); tft.drawLine(bx-2, by, bx+2, by, col); tft.drawLine(bx+2, by, bx-1, by+4, col);
      } else if (cmd == "HEART" && nCnt >= 2) {
        int hx = nums[0], hy = nums[1];
        tft.fillCircle(hx-2, hy-1, 2, col); tft.fillCircle(hx+2, hy-1, 2, col); tft.fillTriangle(hx-4, hy, hx+4, hy, hx, hy+4, col);
      }
    }
  }
}

// ================= INPUT =================
void wheelTurn(int dir) {
  if (!screenOn) return;
  playSound(1, true);
  uint8_t p = activeUpperPill();
  if (p == 3) {
    if (!pomoRunning) {
      if (!pomoIsBreak) { pomoSetMinutes = constrain(pomoSetMinutes + dir, 1, 60); pomoSecondsLeft = pomoSetMinutes * 60; }
      else              { pomoBreakMinutes = constrain(pomoBreakMinutes + dir, 1, 30); pomoSecondsLeft = pomoBreakMinutes * 60; }
      needsPartialRedraw = true;
    } else { themeIdx = (themeIdx + dir + 5) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  } else if (p == 5 && !chessRunning && !chessTimeUp) {
    chessSetMinutes = constrain(chessSetMinutes + dir, 1, 60);
    chessWhiteSec = chessBlackSec = chessSetMinutes * 60; needsPartialRedraw = true;
  } else if (p == 6 && !eggRunning) {
    eggSetMinutes = constrain(eggSetMinutes + dir, 1, 90);
    eggSecondsLeft = eggSetMinutes * 60; needsPartialRedraw = true;
  } else if (p >= 8 && p < 14 && (p - 8) < store.count) {
    int ci = p - 8;
    if (store.apps[ci].type == 0 && !custRun[ci]) {
      custVal[ci] = constrain((custVal[ci] / 60) + dir, 1, 90) * 60; needsPartialRedraw = true;
    } else if (store.apps[ci].type == 1) {
      custVal[ci] = constrain(custVal[ci] + dir, 0, store.apps[ci].target);
      if (custVal[ci] == store.apps[ci].target) playSound(3);
      needsPartialRedraw = true;
    }
  } else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) {
    handleCodePillInput(p - 14, 0, dir);
  } else {
    themeIdx = (themeIdx + dir + 5) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true;
  }
}

void wheelClick() {
  if (!screenOn) {
    screenOn = true; setBacklightPWM(currentBrightness);
    needsFullRedraw = true; lowerNeedsFullRedraw = true; playSound(2); return;
  }
  playSound(2);
  uint8_t p = activeUpperPill();
  if (p <= 2) { themeIdx = (themeIdx + 1) % 5; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
  else if (p == 3) { pomoRunning = !pomoRunning; needsPartialRedraw = true; }
  else if (p == 4) { swRunning = !swRunning; needsPartialRedraw = true; }
  else if (p == 5) {
    if (chessTimeUp) { chessTimeUp = false; chessWhiteSec = chessBlackSec = chessSetMinutes * 60; chessTurn = 0; needsFullRedraw = true; }
    else if (!chessRunning) { chessRunning = true; needsPartialRedraw = true; }
    else { chessTurn = 1 - chessTurn; needsPartialRedraw = true; }
  } else if (p == 6) { eggRunning = !eggRunning; needsPartialRedraw = true; }
  else if (p == 7) { breathRunning = !breathRunning; if (!breathRunning) breathTick = 0; needsFullRedraw = true; }
  else if (p >= 8 && p < 14 && (p - 8) < store.count) {
    int ci = p - 8;
    if (store.apps[ci].type == 0) { custRun[ci] = !custRun[ci]; needsPartialRedraw = true; }
    else { custVal[ci] = (custVal[ci] < store.apps[ci].target) ? custVal[ci] + 1 : 0; if (custVal[ci] == store.apps[ci].target) playSound(3); needsPartialRedraw = true; }
  } else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) {
    handleCodePillInput(p - 14, 1, 0);
  } else if (p >= 18) {
    upAnimPlaying = !upAnimPlaying;
  }
}

void wheelHold() {
  playSound(2);
  uint8_t p = activeUpperPill();
  if (p == 3 && (pomoRunning || pomoIsBreak)) { pomoRunning = false; pomoIsBreak = false; pomoSecondsLeft = pomoSetMinutes * 60; needsFullRedraw = true; }
  else if (p == 4 && (swRunning || swSeconds > 0)) { swRunning = false; swSeconds = 0; needsPartialRedraw = true; }
  else if (p == 5 && (chessRunning || chessWhiteSec != chessSetMinutes*60 || chessBlackSec != chessSetMinutes*60)) {
    chessRunning = false; chessTimeUp = false; chessWhiteSec = chessBlackSec = chessSetMinutes * 60; chessTurn = 0; needsFullRedraw = true;
  } else if (p == 6 && (eggRunning || eggSecondsLeft != eggSetMinutes*60)) { eggRunning = false; eggSecondsLeft = eggSetMinutes * 60; needsPartialRedraw = true; }
  else if (p >= 8 && p < 14 && (p - 8) < store.count && (custRun[p-8] || (store.apps[p-8].type == 1 && custVal[p-8] > 0))) {
    resetCustomRuntime(p - 8); needsPartialRedraw = true;
  } else if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count && uCodeRun[p-14]) {
    handleCodePillInput(p - 14, 2, 0);
  } else {
    screenOn = !screenOn;
    setBacklightPWM(screenOn ? currentBrightness : 0);
    if (screenOn) { prevUpAnimFrame = -1; needsFullRedraw = true; lowerNeedsFullRedraw = true; }
    else { tft.fillScreen(ST77XX_BLACK); tft2.fillScreen(ST77XX_BLACK); }
  }
}

// ================= UPPER & LOWER SCREEN RENDERERS =================
void drawCircularBezel(uint16_t ringColor) { tft.drawCircle(120, 120, 118, 0x3186); tft.drawCircle(120, 120, 115, ringColor); }

void drawProgressDots(float progress, uint16_t activeColor, bool forceRedraw) {
  int totalDots = 36, activeDots = round(progress * totalDots);
  if (!forceRedraw && activeDots == lastDrawnDots) return;
  for (int i = 0; i < totalDots; i++) {
    if (forceRedraw || (i < activeDots) != (i < lastDrawnDots)) {
      float a = (i * 10.0f - 90.0f) * PI / 180.0f;
      tft.fillCircle(120 + cos(a) * 102, 120 + sin(a) * 102, 3, (i < activeDots) ? activeColor : 0x2104);
    }
  }
  lastDrawnDots = activeDots;
}

void drawSavedAnimOnRound(int slotIdx, int frameIdx, bool forceFull) {
  if (!loadAnimSlotFS(slotIdx)) return;
  bool is24 = (animIdx.items[slotIdx].target == 1);
  int W = is24 ? 24 : 18, H = is24 ? 24 : 32;
  int ox = is24 ? 0 : 57, oy = is24 ? 0 : 8, sz = is24 ? 10 : 7;
  for (int r = 0; r < H; r++) for (int c = 0; c < W; c++) {
    int i = r * W + c;
    uint16_t col = animBuf[frameIdx][i];
    if (forceFull || prevUpAnimFrame < 0 || col != animBuf[prevUpAnimFrame][i]) {
      tft.fillRect(ox + c * sz, oy + r * sz, sz, sz, col);
    }
  }
  prevUpAnimFrame = frameIdx;
}

void drawUpperUI(bool full) {
  if (!screenOn) return;
  uint8_t p = activeUpperPill();
  if (p >= 14 && p < 18 && (p - 14) < uCodeMeta.count) { drawCodePill(p - 14, full); return; }
  if (p >= 18 && (p - 18) < animIdx.count) {
    int ai = p - 18;
    if (full) { tft.fillScreen(ST77XX_BLACK); prevUpAnimFrame = -1; upAnimFrame = 0; }
    drawSavedAnimOnRound(ai, upAnimFrame % max(1, (int)animIdx.items[ai].len), full);
    return;
  }

  uint16_t accent = ACCENT_COLORS[themeIdx];
  if (p >= 8 && p < 14 && (p - 8) < store.count) {
    accent = PIX_PALETTE[store.apps[p - 8].colorIdx & 0x07];
    if (accent == 0) accent = 0xFD20;
  }
  if (full) {
    tft.fillScreen(ST77XX_BLACK);
    drawCircularBezel((p == 3 && pomoIsBreak) ? 0x07FF : accent);
    lastDrawnDots = -1;
    prevSecX = 120; prevSecY = 120; prevMinX = 120; prevMinY = 120; prevHrX = 120; prevHrY = 120;
  }

  if (p == 0) {
    if (full) {
      tft.setTextSize(1); tft.setTextColor(accent, ST77XX_BLACK); tft.setCursor(86, 48); tft.print("DESK CLOCK");
      tft.fillRoundRect(82, 152, 24, 16, 6, accent); tft.fillRoundRect(134, 152, 24, 16, 6, accent);
      tft.fillCircle(94, 160, 4, ST77XX_BLACK); tft.fillCircle(146, 160, 4, ST77XX_BLACK);
    }
    char buf[10]; sprintf(buf, "%02d:%02d", clockHour, clockMin);
    tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(62, 90); tft.print(buf);
    char sb[5]; sprintf(sb, ":%02d", clockSec);
    tft.setTextSize(2); tft.setTextColor(accent, ST77XX_BLACK); tft.setCursor(102, 126); tft.print(sb);
    drawProgressDots(clockSec / 60.0f, accent, full);
  } else if (p == 1) {
    if (full) {
      for (int h = 0; h < 12; h++) {
        float a = (h * 30.0f - 90.0f) * PI / 180.0f;
        tft.drawLine(120 + cos(a)*90, 120 + sin(a)*90, 120 + cos(a)*100, 120 + sin(a)*100, (h % 3 == 0) ? accent : 0x7BEF);
      }
    }
    tft.drawLine(120, 120, prevHrX, prevHrY, ST77XX_BLACK);
    tft.drawLine(120, 120, prevMinX, prevMinY, ST77XX_BLACK);
    tft.drawLine(120, 120, prevSecX, prevSecY, ST77XX_BLACK);
    float ha = (((clockHour % 12) + clockMin / 60.0f) * 30.0f - 90.0f) * PI / 180.0f;
    float ma = ((clockMin + clockSec / 60.0f) * 6.0f - 90.0f) * PI / 180.0f;
    float sa = (clockSec * 6.0f - 90.0f) * PI / 180.0f;
    prevHrX = 120 + cos(ha)*48;  prevHrY = 120 + sin(ha)*48;
    prevMinX = 120 + cos(ma)*74; prevMinY = 120 + sin(ma)*74;
    prevSecX = 120 + cos(sa)*84; prevSecY = 120 + sin(sa)*84;
    tft.drawLine(120, 120, prevHrX, prevHrY, ST77XX_WHITE);
    tft.drawLine(120, 120, prevMinX, prevMinY, 0xBDF7);
    tft.drawLine(120, 120, prevSecX, prevSecY, accent);
    tft.fillCircle(120, 120, 5, accent);
  } else if (p == 2) {
    if (full && loadAnimSlotFS(0)) {
      for (int r = 10; r < 22; r++) for (int c = 4; c < 14; c++) {
        uint16_t col = animBuf[0][r * 18 + c];
        tft.fillRoundRect(75 + (c - 4) * 9, 96 + (r - 10) * 9, 7, 7, 1, col == 0 ? 0x1082 : col);
      }
    }
    char buf[10]; sprintf(buf, "%02d:%02d", clockHour, clockMin);
    tft.setTextSize(3); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(76, 54); tft.print(buf);
    drawProgressDots(clockSec / 60.0f, accent, full);
  } else if (p == 3) {
    uint16_t mc = pomoIsBreak ? 0x07FF : accent;
    if (full) {
      tft.setTextSize(2); tft.setTextColor(mc, ST77XX_BLACK);
      tft.setCursor(pomoIsBreak ? 62 : 74, 52); tft.print(pomoIsBreak ? "BREAK TIME" : " POMODORO ");
    }
    char buf[10]; sprintf(buf, "%02d:%02d", pomoSecondsLeft / 60, pomoSecondsLeft % 60);
    tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(62, 98); tft.print(buf);
    tft.setTextSize(2); tft.setTextColor(pomoRunning ? 0x07E0 : 0xFD20, ST77XX_BLACK); tft.setCursor(74, 150);
    tft.print(pomoRunning ? (pomoIsBreak ? " RELAXING " : " FOCUSING ") : "  PAUSED  ");
    drawProgressDots((float)pomoSecondsLeft / ((pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60), mc, full);
  } else if (p == 4) {
    if (full) { tft.setTextSize(2); tft.setTextColor(accent, ST77XX_BLACK); tft.setCursor(66, 52); tft.print("STOPWATCH"); }
    char buf[10]; sprintf(buf, "%02d:%02d", swSeconds / 60, swSeconds % 60);
    tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(62, 98); tft.print(buf);
    tft.setTextSize(2); tft.setTextColor(swRunning ? 0x07FF : 0xBDF7, ST77XX_BLACK); tft.setCursor(74, 150);
    tft.print(swRunning ? " RUNNING  " : "  READY   ");
    drawProgressDots((swSeconds % 60) / 60.0f, accent, full);
  } else if (p == 5) {
    if (full) {
      tft.drawLine(30, 120, 210, 120, accent);
      tft.setTextSize(1); tft.setTextColor(0xBDF7, ST77XX_BLACK);
      tft.setCursor(104, 42); tft.print("WHITE"); tft.setCursor(104, 134); tft.print("BLACK");
    }
    tft.fillCircle(58, 74, 6, (chessTurn == 0 && chessRunning) ? 0x07E0 : 0x2104);
    tft.fillCircle(58, 166, 6, (chessTurn == 1 && chessRunning) ? 0x07E0 : 0x2104);
    char wb[10], bb[10];
    sprintf(wb, "%02d:%02d", chessWhiteSec / 60, chessWhiteSec % 60);
    sprintf(bb, "%02d:%02d", chessBlackSec / 60, chessBlackSec % 60);
    tft.setTextSize(3);
    tft.setTextColor(chessTurn == 0 ? ST77XX_WHITE : 0x7BEF, ST77XX_BLACK); tft.setCursor(76, 64); tft.print(wb);
    tft.setTextColor(chessTurn == 1 ? ST77XX_WHITE : 0x7BEF, ST77XX_BLACK); tft.setCursor(76, 156); tft.print(bb);
    if (chessTimeUp) { tft.setTextSize(2); tft.setTextColor(0xF800, ST77XX_BLACK); tft.setCursor(72, 102); tft.print("TIME UP!"); }
  } else if (p == 6) {
    if (full) { tft.setTextSize(2); tft.setTextColor(0xFFE0, ST77XX_BLACK); tft.setCursor(66, 52); tft.print("EGG TIMER"); }
    char buf[10]; sprintf(buf, "%02d:%02d", eggSecondsLeft / 60, eggSecondsLeft % 60);
    tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(62, 98); tft.print(buf);
    tft.setTextSize(2); tft.setTextColor(eggRunning ? 0x07E0 : 0xFFE0, ST77XX_BLACK); tft.setCursor(74, 150);
    tft.print(eggRunning ? " BOILING  " : "  READY   ");
    drawProgressDots((float)eggSecondsLeft / (eggSetMinutes * 60), 0xFFE0, full);
  } else if (p == 7) {
    if (!breathRunning) {
      if (full) {
        tft.setTextSize(2); tft.setTextColor(0x07FF, ST77XX_BLACK); tft.setCursor(54, 72); tft.print("BOX BREATHE");
        tft.setTextSize(1); tft.setTextColor(0xBDF7, ST77XX_BLACK);
        tft.setCursor(66, 120); tft.print("4s In - 4s Hold"); tft.setCursor(64, 136); tft.print("4s Out - 4s Hold");
        tft.setTextColor(accent, ST77XX_BLACK); tft.setCursor(70, 165); tft.print("Click to Start");
      }
    } else {
      int ph = breathTick / 4, st = breathTick % 4;
      int r = ph == 0 ? 28 + (st + 1) * 10 : ph == 1 ? 68 : ph == 2 ? 68 - (st + 1) * 10 : 28;
      const char* lbl = ph == 0 ? "INHALE" : ph == 2 ? "EXHALE" : "HOLD";
      uint16_t bc = ph == 0 ? 0x07E0 : ph == 1 ? 0xFD20 : ph == 2 ? 0x07FF : 0xF81F;
      tft.fillCircle(120, 120, 74, ST77XX_BLACK);
      tft.drawCircle(120, 120, r, bc); tft.drawCircle(120, 120, r - 2, bc);
      tft.setTextSize(2); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
      tft.setCursor(120 - strlen(lbl) * 6, 112); tft.print(lbl);
    }
  } else if (p >= 8 && p < 14 && (p - 8) < store.count) {
    int ci = p - 8; CustomApp& ca = store.apps[ci];
    if (full) { tft.setTextSize(2); tft.setTextColor(accent, ST77XX_BLACK); tft.setCursor(120 - strlen(ca.name) * 6, 52); tft.print(ca.name); }
    if (ca.type == 0) {
      char buf[10]; sprintf(buf, "%02d:%02d", custVal[ci] / 60, custVal[ci] % 60);
      tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(62, 98); tft.print(buf);
      tft.setTextSize(2); tft.setTextColor(custRun[ci] ? 0x07E0 : accent, ST77XX_BLACK); tft.setCursor(74, 150);
      tft.print(custRun[ci] ? " RUNNING  " : "  PAUSED  ");
      drawProgressDots((float)custVal[ci] / max(1, ca.target * 60), accent, full);
    } else {
      char buf[12]; sprintf(buf, " %d/%d ", custVal[ci], ca.target);
      tft.setTextSize(4); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK); tft.setCursor(120 - strlen(buf) * 12, 98); tft.print(buf);
      tft.setTextSize(2); tft.setTextColor(custVal[ci] >= ca.target ? 0x07E0 : accent, ST77XX_BLACK); tft.setCursor(72, 150);
      tft.print(custVal[ci] >= ca.target ? "COMPLETE!" : " CLICK +1 ");
      drawProgressDots((float)custVal[ci] / max(1, (int)ca.target), accent, full);
    }
  }
}

void matDrawDigit(int dIdx, int ox, int oy, uint16_t col, int maxX, int maxY) {
  if (dIdx < 0 || dIdx > 10) return;
  int w = (dIdx == 10) ? 3 : 5;
  for (int r = 0; r < 7; r++) {
    uint8_t rb = FONT_5X7[dIdx][r];
    for (int k = 0; k < w; k++) {
      if ((rb >> (w - 1 - k)) & 1) {
        int x = ox + k, y = oy + r;
        if (x >= 0 && x < maxX && y >= 0 && y < maxY) matBuf[y][x] = col;
      }
    }
  }
}

void drawLowerUI(bool forceFull) {
  if (!screenOn) return;
  uint8_t lp = activeLowerPill();
  bool land = (currentOri != 0);
  int maxX = land ? 32 : 18, maxY = land ? 18 : 32;
  uint16_t accent = ACCENT_COLORS[themeIdx];

  if (forceFull) {
    tft2.fillScreen(ST77XX_BLACK);
    memset(prevMatBuf, 0xAA, sizeof(prevMatBuf));
  }

  if (lp >= 8 && lp < 14 && (lp - 8) < animIdx.count) {
    int ai = lp - 8;
    if (loadAnimSlotFS(ai)) {
      int f = loAnimFrame % max(1, (int)animIdx.items[ai].len);
      int sz = land ? 3 : 5, bl = land ? 2 : 4, ox = land ? 53 : 19, oy = land ? 16 : 0;
      for (int r = 0; r < 32; r++) for (int c = 0; c < 18; c++) {
        uint16_t col = animBuf[f][r * 18 + c];
        uint16_t dc = (col == 0) ? 0x1082 : col;
        if (forceFull || prevMatBuf[r][c] != dc) {
          tft2.fillRect(ox + c * sz, oy + r * sz, bl, bl, dc);
          prevMatBuf[r][c] = dc;
        }
      }
    }
    return;
  }

  for (int y = 0; y < maxY; y++) for (int x = 0; x < maxX; x++) matBuf[y][x] = 0x1082;

  if (lp >= 14 && (lp - 14) < lCodeMeta.count) {
    String s = String(lScripts[lp - 14]);
    uint8_t up = activeUpperPill();
    int uVal = (up >= 14 && up < 18 && (up - 14) < uCodeMeta.count) ? uCodeVal[up - 14] : clockSec;
    int pos = 0;
    while (pos < (int)s.length()) {
      int nl = s.indexOf('\n', pos); if (nl < 0) nl = s.length();
      String line = s.substring(pos, nl); line.trim(); pos = nl + 1;
      if (line.length() == 0 || line.startsWith("@") || line.startsWith("#")) continue;
      int sp = line.indexOf(' ');
      String cmd = (sp > 0) ? line.substring(0, sp) : line;
      int lsp = line.lastIndexOf(' ');
      uint16_t col = (lsp > 0 && line.charAt(lsp + 1) == '#') ? parseHex565(line.substring(lsp + 1)) : accent;

      if (cmd == "FILL") {
        for (int y = 0; y < maxY; y++) for (int x = 0; x < maxX; x++) matBuf[y][x] = col;
      } else if (cmd == "RAIN") {
        for (int x = 0; x < maxX; x += 2) { int y = (x * 3 + loAnimFrame * 2) % maxY; matBuf[y][x] = col; matBuf[(y + 1) % maxY][x] = ST77XX_WHITE; }
      } else if (cmd == "BAR") {
        int s1 = line.indexOf(' ', 4), s2 = line.indexOf(' ', s1 + 1);
        String src = line.substring(4, s1);
        float mx = max(1.0f, line.substring(s1 + 1, s2).toFloat());
        int fw = round(((src == "SS" ? clockSec : uVal) / mx) * (maxX - 2));
        for (int x = 1; x < maxX - 1; x++) { matBuf[maxY - 3][x] = (x - 1) < fw ? col : 0x18E3; matBuf[maxY - 2][x] = (x - 1) < fw ? col : 0x18E3; }
      } else if (cmd == "DIGITS") {
        int s1 = line.indexOf(' ', 7), s2 = line.indexOf(' ', s1 + 1), s3 = line.indexOf(' ', s2 + 1);
        int ox = line.substring(7, s1).toInt(), oy = line.substring(s1 + 1, s2).toInt();
        String src = line.substring(s2 + 1, s3);
        if (src == "TIME") {
          if (!land) {
            matDrawDigit(clockHour / 10, ox, oy, col, maxX, maxY); matDrawDigit(clockHour % 10, ox + 7, oy, col, maxX, maxY);
            matDrawDigit(clockMin / 10, ox, oy + 9, col, maxX, maxY); matDrawDigit(clockMin % 10, ox + 7, oy + 9, col, maxX, maxY);
          } else {
            matDrawDigit(clockHour / 10, ox, oy, col, maxX, maxY); matDrawDigit(clockHour % 10, ox + 6, oy, col, maxX, maxY);
            matDrawDigit(10, ox + 11, oy, col, maxX, maxY);
            matDrawDigit(clockMin / 10, ox + 15, oy, col, maxX, maxY); matDrawDigit(clockMin % 10, ox + 21, oy, col, maxX, maxY);
          }
        } else {
          matDrawDigit((uVal / 10) % 10, ox, oy, col, maxX, maxY); matDrawDigit(uVal % 10, ox + 6, oy, col, maxX, maxY);
        }
      } else {
        int n[4], nc = 0, c = sp + 1;
        while (c < (int)line.length() && nc < 4) { int nx = line.indexOf(' ', c); if (nx < 0) nx = line.length(); String t = line.substring(c, nx); if (t.startsWith("#")) break; n[nc++] = t.toInt(); c = nx + 1; }
        if (cmd == "PIXEL" && nc >= 2 && n[0] >= 0 && n[0] < maxX && n[1] >= 0 && n[1] < maxY) matBuf[n[1]][n[0]] = col;
        else if (cmd == "RECT" && nc >= 4) {
          for (int x = n[0]; x < n[0] + n[2]; x++) if (x >= 0 && x < maxX) { if (n[1] >= 0 && n[1] < maxY) matBuf[n[1]][x] = col; if (n[1] + n[3] - 1 >= 0 && n[1] + n[3] - 1 < maxY) matBuf[n[1] + n[3] - 1][x] = col; }
          for (int y = n[1]; y < n[1] + n[3]; y++) if (y >= 0 && y < maxY) { if (n[0] >= 0 && n[0] < maxX) matBuf[y][n[0]] = col; if (n[0] + n[2] - 1 >= 0 && n[0] + n[2] - 1 < maxX) matBuf[y][n[0] + n[2] - 1] = col; }
        } else if (cmd == "FILLRECT" && nc >= 4) {
          for (int y = n[1]; y < n[1] + n[3]; y++) for (int x = n[0]; x < n[0] + n[2]; x++) if (x >= 0 && x < maxX && y >= 0 && y < maxY) matBuf[y][x] = col;
        }
      }
    }
  } else if (lp == 0) {
    if (!land) {
      matDrawDigit(clockHour / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockHour % 10, 10, 4, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(clockMin / 10, 3, 16, accent, maxX, maxY);      matDrawDigit(clockMin % 10, 10, 16, accent, maxX, maxY);
    } else {
      matDrawDigit(clockHour / 10, 3, 5, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockHour % 10, 9, 5, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(10, 14, 5, accent, maxX, maxY);
      matDrawDigit(clockMin / 10, 18, 5, ST77XX_WHITE, maxX, maxY); matDrawDigit(clockMin % 10, 24, 5, ST77XX_WHITE, maxX, maxY);
    }
  } else if (lp == 1) {
    int m = pomoSecondsLeft / 60, s = pomoSecondsLeft % 60;
    uint16_t pc = pomoIsBreak ? 0x07FF : accent;
    float pr = (float)pomoSecondsLeft / max(1, (pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60);
    if (!land) {
      matDrawDigit(m / 10, 3, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 10, 2, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(s / 10, 3, 11, pc, maxX, maxY);          matDrawDigit(s % 10, 10, 11, pc, maxX, maxY);
      int fh = round(pr * 14);
      for (int x = 2; x < 16; x++) for (int y = 27; y < 30; y++) matBuf[y][x] = ((x - 2) < fh) ? pc : 0x18E3;
    } else {
      matDrawDigit(m / 10, 3, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 9, 2, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(10, 14, 2, pc, maxX, maxY);
      matDrawDigit(s / 10, 18, 2, ST77XX_WHITE, maxX, maxY); matDrawDigit(s % 10, 24, 2, ST77XX_WHITE, maxX, maxY);
      int fw = round(pr * 28);
      for (int x = 0; x < 28; x++) { matBuf[13][2 + x] = (x < fw) ? pc : 0x18E3; matBuf[14][2 + x] = (x < fw) ? pc : 0x18E3; }
    }
  } else if (lp == 2) {
    uint16_t wC = (chessTurn == 0) ? (chessRunning ? 0x07E0 : ST77XX_WHITE) : 0x2104;
    uint16_t bC = (chessTurn == 1) ? (chessRunning ? 0x07E0 : ST77XX_WHITE) : 0x2104;
    if (!land) {
      for (int y = 2; y < 14; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = wC;
      for (int x = 1; x < 17; x++) matBuf[15][x] = accent;
      for (int y = 17; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = bC;
    } else {
      for (int y = 2; y < 16; y++) for (int x = 2; x < 14; x++) matBuf[y][x] = wC;
      for (int y = 1; y < 17; y++) matBuf[y][15] = accent;
      for (int y = 2; y < 16; y++) for (int x = 17; x < 30; x++) matBuf[y][x] = bC;
    }
  } else if (lp == 3) {
    int val = (activeUpperPill() == 6) ? eggSecondsLeft : swSeconds;
    int m = val / 60, s = val % 60;
    if (!land) {
      matDrawDigit(m / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 10, 4, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(s / 10, 3, 15, accent, maxX, maxY);      matDrawDigit(s % 10, 10, 15, accent, maxX, maxY);
    } else {
      matDrawDigit(m / 10, 3, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(m % 10, 9, 4, ST77XX_WHITE, maxX, maxY);
      matDrawDigit(10, 14, 4, accent, maxX, maxY);
      matDrawDigit(s / 10, 18, 4, ST77XX_WHITE, maxX, maxY); matDrawDigit(s % 10, 24, 4, ST77XX_WHITE, maxX, maxY);
    }
  } else if (lp == 4) {
    int ph = breathTick / 4;
    uint16_t cols[4] = {0x07E0, 0xFD20, 0x07FF, 0xF81F};
    uint16_t col = breathRunning ? cols[ph] : 0x07FF;
    int hw = breathRunning ? (ph == 0 ? (breathTick % 4 + 1) * 3 + 2 : ph == 1 ? 14 : ph == 2 ? 14 - (breathTick % 4 + 1) * 3 : 2) : 6;
    if (!land) { for (int y = 30 - hw * 2; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = col; }
    else       { for (int y = 3; y < 15; y++) for (int x = 16 - hw; x < 16 + hw; x++) matBuf[y][x] = col; }
  } else if (lp == 5) {
    uint8_t up = activeUpperPill();
    int ci = (up >= 8 && up < 14 && (up - 8) < store.count) ? (up - 8) : 0;
    uint16_t col = PIX_PALETTE[store.apps[ci].colorIdx & 0x07];
    float pr = (float)custVal[ci] / max(1, (int)store.apps[ci].target);
    if (!land) { int h = round(pr * 28); for (int y = 30 - h; y < 30; y++) for (int x = 2; x < 16; x++) matBuf[y][x] = col; }
    else       { int w = round(pr * 28); for (int y = 3; y < 15; y++) for (int x = 2; x < 2 + w; x++) matBuf[y][x] = col; }
  } else if (lp == 6) {
    const char* cup[8] = {"00202000","00020200","01111100","01222110","01222101","01111110","00111100","02222220"};
    int sh = loAnimFrame % 2;
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
      uint8_t v = cup[r][c] - '0';
      if (v) { int px = (land ? 12 : 5) + c + (r < 2 ? sh : 0), py = (land ? 5 : 12) + r; if (px < maxX && py < maxY) matBuf[py][px] = PIX_PALETTE[v]; }
    }
  } else {
    for (int x = 0; x < maxX; x += 2) { int y = (x * 3 + loAnimFrame * 2) % maxY; matBuf[y][x] = 0x07FF; matBuf[(y + 1) % maxY][x] = ST77XX_WHITE; }
  }

  int ox = land ? 0 : 19, oy = land ? 19 : 0;
  for (int y = 0; y < maxY; y++) for (int x = 0; x < maxX; x++) {
    uint16_t col = matBuf[y][x];
    if (forceFull || col != prevMatBuf[y][x]) {
      tft2.fillRect(ox + x * 5, oy + y * 5, 4, 4, col);
      prevMatBuf[y][x] = col;
    }
  }
}

void flushDraw() {
  if (needsFullRedraw || needsPartialRedraw) {
    drawUpperUI(needsFullRedraw);
    drawLowerUI(needsFullRedraw || lowerNeedsFullRedraw);
    needsFullRedraw = false;
    needsPartialRedraw = false;
    lowerNeedsFullRedraw = false;
  }
}

void drawVolumeOSD() {
  if (!screenOn) return;
  volOsdActive = true;
  volOsdUntil = millis() + 1400;
  tft.fillRoundRect(42, 86, 156, 68, 10, ST77XX_BLACK);
  tft.drawRoundRect(42, 86, 156, 68, 10, 0xFD20);
  char vb[14]; sprintf(vb, "VOL: %d%%", masterVol);
  tft.setTextSize(2); tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(120 - strlen(vb) * 6, 98); tft.print(vb);
  tft.drawRect(56, 126, 128, 14, 0x7BEF);
  int fw = map(masterVol, 0, 100, 0, 124);
  if (fw > 0) tft.fillRect(58, 128, fw, 10, 0xFD20);
  if (fw < 124) tft.fillRect(58 + fw, 128, 124 - fw, 10, ST77XX_BLACK);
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

void handleGetStudio() {
  String json = "{\"apps\":[";
  for (int i = 0; i < store.count; i++) {
    if (i > 0) json += ",";
    json += "{\"name\":\"" + String(store.apps[i].name) + "\",\"type\":" + String(store.apps[i].type) + ",\"target\":" + String(store.apps[i].target) + ",\"color\":" + String(store.apps[i].colorIdx) + "}";
  }
  json += "],\"anims\":[";
  for (int i = 0; i < animIdx.count; i++) {
    if (i > 0) json += ",";
    json += "{\"name\":\"" + String(animIdx.items[i].name) + "\",\"tgt\":" + String(animIdx.items[i].target) + ",\"len\":" + String(animIdx.items[i].len) + ",\"fps\":" + String(animIdx.items[i].fps) + ",\"partner\":" + String(animIdx.items[i].partner) + "}";
  }
  json += "],\"uScripts\":[";
  for (int i = 0; i < uCodeMeta.count; i++) {
    if (i > 0) json += ",";
    json += "{\"name\":\"" + String(uCodeMeta.names[i]) + "\",\"partner\":" + String(uCodeMeta.partners[i]) + ",\"code\":\"" + escapeJson(uScripts[i]) + "\"}";
  }
  json += "],\"lScripts\":[";
  for (int i = 0; i < lCodeMeta.count; i++) {
    if (i > 0) json += ",";
    json += "{\"name\":\"" + String(lCodeMeta.names[i]) + "\",\"partner\":" + String(lCodeMeta.partners[i]) + ",\"code\":\"" + escapeJson(lScripts[i]) + "\"}";
  }
  json += "],\"sfx\":[";
  for (int i = 0; i < 4; i++) {
    if (i > 0) json += ",";
    SfxSlot& sl = sfxStore.slots[i];
    json += "{\"name\":\"" + String(sl.name) + "\",\"mode\":" + String(sl.mode) + ",\"steps\":[";
    for (int j = 0; j < sl.count; j++) { if (j > 0) json += ","; json += "[" + String(sl.steps[j].freq) + "," + String(sl.steps[j].duty) + "," + String(sl.steps[j].ms) + "]"; }
    json += "]}";
  }
  json += "],\"vibe\":[";
  for (int i = 0; i < 4; i++) {
    if (i > 0) json += ",";
    VibeSlot& vs = vibeStore.slots[i];
    json += "{\"name\":\"" + String(vs.name) + "\",\"steps\":[";
    for (int j = 0; j < vs.count; j++) { if (j > 0) json += ","; json += "[" + String(vs.steps[j].pwr) + "," + String(vs.steps[j].ms) + "]"; }
    json += "]}";
  }
  json += "]}";
  reply(200, "application/json", json);
}

void parseStepsString(const String& str, int slotIdx, bool isPreview) {
  SfxSlot& dst = isPreview ? previewSlot : sfxStore.slots[constrain(slotIdx, 0, 3)];
  dst.count = 0; int pos = 0;
  while (pos < (int)str.length() && dst.count < MAX_SFX_STEPS) {
    int semi = str.indexOf(';', pos); if (semi < 0) semi = str.length();
    String tok = str.substring(pos, semi); pos = semi + 1;
    int c1 = tok.indexOf(','), c2 = tok.indexOf(',', c1 + 1);
    if (c1 > 0 && c2 > c1) {
      dst.steps[dst.count].freq = constrain(tok.substring(0, c1).toInt(), 0, 5000);
      dst.steps[dst.count].duty = constrain(tok.substring(c1 + 1, c2).toInt(), 0, 128);
      dst.steps[dst.count].ms   = constrain(tok.substring(c2 + 1).toInt(), 1, 2000);
      dst.count++;
    }
  }
}

void parseVibeString(const String& str, int slotIdx, bool isPreview) {
  VibeSlot& dst = isPreview ? vibePreview : vibeStore.slots[constrain(slotIdx, 0, 3)];
  dst.count = 0; int pos = 0;
  while (pos < (int)str.length() && dst.count < MAX_VIBE_STEPS) {
    int semi = str.indexOf(';', pos); if (semi < 0) semi = str.length();
    String tok = str.substring(pos, semi); pos = semi + 1;
    int c1 = tok.indexOf(',');
    if (c1 > 0) {
      dst.steps[dst.count].pwr = constrain(tok.substring(0, c1).toInt(), 0, 255);
      dst.steps[dst.count].ms  = constrain(tok.substring(c1 + 1).toInt(), 1, 2000);
      dst.count++;
    }
  }
}

void handleTestSfx()  { parseStepsString(server.arg("plain"), -1, true); previewSlot.mode = 0; triggerSfx(-1, true, 3, false); reply(200, "text/plain", "OK"); }
void handleSaveSfx()  { String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1); if (p1 >= 0 && p2 > p1) { int slot = constrain(b.substring(0, p1).toInt(), 0, 3); b.substring(p1 + 1, p2).toCharArray(sfxStore.slots[slot].name, 15); sfxStore.slots[slot].mode = 0; parseStepsString(b.substring(p2 + 1), slot, false); saveSfxFS(); playSound(slot + 1); } reply(200, "text/plain", "OK"); }
void handleTestVibe() { parseVibeString(server.arg("plain"), -1, true); triggerVibe(-1, true, 3, false); reply(200, "text/plain", "OK"); }
void handleSaveVibe() { String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1); if (p1 >= 0 && p2 > p1) { int slot = constrain(b.substring(0, p1).toInt(), 0, 3); b.substring(p1 + 1, p2).toCharArray(vibeStore.slots[slot].name, 15); parseVibeString(b.substring(p2 + 1), slot, false); saveVibeFS(); triggerVibe(slot, false, slot + 1, false); } reply(200, "text/plain", "OK"); }

void handleSaveWav() {
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1 + 1);
  if (p1 >= 0 && p2 > p1) {
    int slot = constrain(b.substring(0, p1).toInt(), 0, 3);
    b.substring(p1 + 1, p2).toCharArray(sfxStore.slots[slot].name, 15);
    String hex = b.substring(p2 + 1);
    uint32_t len = min((uint32_t)(hex.length() / 2), (uint32_t)MAX_WAV_BYTES);
    stopAllAudio();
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
    b.substring(0, p1).toCharArray(store.apps[idx].name, 13);
    store.apps[idx].type = constrain(b.substring(p1 + 1, p2).toInt(), 0, 1);
    store.apps[idx].target = constrain(b.substring(p2 + 1, p3).toInt(), 1, 99);
    store.apps[idx].colorIdx = constrain(b.substring(p3 + 1).toInt(), 1, 7);
    resetCustomRuntime(idx); saveAppsFS(); playSound(2);
  }
  reply(200, "text/plain", "OK");
}

void handleDelApp() {
  int idx = server.arg("val").toInt();
  if (idx >= 0 && idx < store.count) {
    for (int i = idx; i < store.count - 1; i++) { store.apps[i] = store.apps[i + 1]; custVal[i] = custVal[i + 1]; custRun[i] = custRun[i + 1]; }
    store.count--;
    for (int o = 0; o < 3; o++) { if (layout.upper[o] == 8 + idx) layout.upper[o] = 0; else if (layout.upper[o] > 8 + idx && layout.upper[o] < 14) layout.upper[o]--; }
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
  loadAnimSlotFS(idx); AnimMeta& m = animIdx.items[idx];
  String json = "{\"name\":\"" + String(m.name) + "\",\"tgt\":" + String(m.target) + ",\"len\":" + String(m.len) + ",\"fps\":" + String(m.fps) + ",\"partner\":" + String(m.partner) + ",\"hex\":\"";
  json.reserve(m.len * 576 * 4 + 90); const char hm[] = "0123456789abcdef";
  for (int f = 0; f < m.len; f++) for (int i = 0; i < 576; i++) { uint16_t c = animBuf[f][i]; json += hm[(c>>12)&15]; json += hm[(c>>8)&15]; json += hm[(c>>4)&15]; json += hm[c&15]; }
  json += "\"}"; reply(200, "application/json", json);
}

void handleSaveAnim() {
  String b = server.arg("plain"); int p1 = b.indexOf('|'), p2 = b.indexOf('|', p1+1), p3 = b.indexOf('|', p2+1), p4 = b.indexOf('|', p3+1), p5 = b.indexOf('|', p4+1), p6 = b.indexOf('|', p5+1);
  if (p1 > 0 && p2 > p1 && p3 > p2 && p4 > p3 && p5 > p4 && p6 > p5) {
    int reqIdx = b.substring(0, p1).toInt(), slot = (reqIdx >= 0 && reqIdx < animIdx.count) ? reqIdx : ((animIdx.count < MAX_SAVED_ANIMS) ? animIdx.count++ : MAX_SAVED_ANIMS - 1);
    b.substring(p1 + 1, p2).toCharArray(animIdx.items[slot].name, 13);
    animIdx.items[slot].target = b.substring(p2 + 1, p3).toInt() ? 1 : 0;
    uint8_t newLen = constrain(b.substring(p3 + 1, p4).toInt(), 1, MAX_ANIM_FRAMES);
    uint8_t newFps = constrain(b.substring(p4 + 1, p5).toInt(), 1, 10);
    animIdx.items[slot].partner = constrain(b.substring(p5 + 1, p6).toInt(), 0, 255);
    String hex = b.substring(p6 + 1);
    if ((int)hex.length() >= newLen * 576 * 4) {
      memset(animBuf, 0, sizeof(animBuf));
      for (int f = 0; f < newLen; f++) for (int i = 0; i < 576; i++) { char tmp[5] = { hex[(f*576+i)*4], hex[(f*576+i)*4+1], hex[(f*576+i)*4+2], hex[(f*576+i)*4+3], 0 }; animBuf[f][i] = (uint16_t)strtoul(tmp, NULL, 16); }
      animIdx.items[slot].len = newLen; animIdx.items[slot].fps = newFps;
      saveAnimSlotFS(slot); saveAnimIdxFS(); prevUpAnimFrame = -1; needsFullRedraw = true; lowerNeedsFullRedraw = true; playSound(2); flushDraw();
      reply(200, "text/plain", String(slot)); return;
    }
  }
  reply(400, "text/plain", "ERR");
}

void handleDelAnim() {
  int idx = server.arg("val").toInt();
  if (idx >= 0 && idx < animIdx.count && animIdx.count > 1) {
    for (int i = idx; i < animIdx.count - 1; i++) { animIdx.items[i] = animIdx.items[i + 1]; if (loadAnimSlotFS(i + 1)) saveAnimSlotFS(i); }
    animIdx.count--; LittleFS.remove(animFilePath(animIdx.count));
    for (int o = 0; o < 3; o++) {
      if (layout.lower[o] == 8 + idx) layout.lower[o] = 0; else if (layout.lower[o] > 8 + idx && layout.lower[o] < 14) layout.lower[o]--;
      if (layout.upper[o] == 18 + idx) layout.upper[o] = 0; else if (layout.upper[o] > 18 + idx) layout.upper[o]--;
    }
    loadedAnimSlot = -1; loadAnimSlotFS(0); saveAnimIdxFS(); saveLayoutFS(); needsFullRedraw = true; lowerNeedsFullRedraw = true; flushDraw();
  }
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
  else if (a == "vibestr") { masterVibe = constrain(server.arg("val").toInt(), 0, 100); saveVibeFS(); triggerVibe(0, false, 1, true); }
  else if (a == "orient") { int m = server.arg("val").toInt(); setOrientation(m); currentTiltAngle = (m == 1) ? -90 : (m == 2 ? 90 : 0); }
  else if (a == "setpair") {
    int ori = constrain(server.arg("ori").toInt(), 0, 2);
    layout.upper[ori] = constrain(server.arg("u").toInt(), 0, 23);
    layout.lower[ori] = constrain(server.arg("l").toInt(), 0, 17);
    saveLayoutFS(); if (ori == currentOri) { prevUpAnimFrame = -1; needsFullRedraw = true; lowerNeedsFullRedraw = true; } playSound(2);
  } else if (a == "setslot") {
    String scr = server.arg("scr"); int ori = constrain(server.arg("ori").toInt(), 0, 2), pill = server.arg("pill").toInt();
    if (scr == "u") {
      layout.upper[ori] = constrain(pill, 0, 23);
      if (pill >= 14 && pill < 18 && uCodeMeta.partners[pill - 14] != 255) layout.lower[ori] = uCodeMeta.partners[pill - 14];
      else if (pill >= 18 && (pill - 18) < animIdx.count && animIdx.items[pill - 18].partner != 255) layout.lower[ori] = animIdx.items[pill - 18].partner;
      if (ori == currentOri && pill >= 18) loadAnimSlotFS(pill - 18);
    } else if (scr == "l") {
      layout.lower[ori] = constrain(pill, 0, 17);
      if (pill >= 8 && pill < 14 && (pill - 8) < animIdx.count && animIdx.items[pill - 8].partner != 255) layout.upper[ori] = animIdx.items[pill - 8].partner;
      else if (pill >= 14 && pill < 18 && lCodeMeta.partners[pill - 14] != 255) layout.upper[ori] = lCodeMeta.partners[pill - 14];
      if (ori == currentOri && pill >= 8 && pill < 14) loadAnimSlotFS(pill - 8);
    }
    saveLayoutFS(); if (ori == currentOri) { prevUpAnimFrame = -1; needsFullRedraw = true; lowerNeedsFullRedraw = true; } playSound(2);
  } else if (a == "mute") isMuted = !isMuted;
  else if (a == "vol") { masterVol = constrain(server.arg("val").toInt(), 0, 100); saveVolFS(); playSound(1, true); }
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
  j += "\"on\":" + String(screenOn ? "true" : "false") + ",\"muted\":" + String(isMuted ? "true" : "false") + ",\"vol\":" + String(masterVol) + ",";
  j += "\"vibeOn\":" + String(vibeEnabled ? "true" : "false") + ",\"vibeStr\":" + String(masterVibe) + ",\"auto\":" + String(autoBrightness ? "true" : "false") + ",";
  j += "\"bright\":" + String(pct) + ",\"ldr\":" + String((int)smoothedLDR) + ",";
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

  if (LittleFS.begin(true)) loadFromFS(); else seedDefaults();

  pinMode(ENC_A, INPUT_PULLUP); pinMode(ENC_B, INPUT_PULLUP); pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(LDR_PIN, INPUT); pinMode(GYRO_POT_PIN, INPUT);
  analogReadResolution(12);
  smoothedLDR = analogRead(LDR_PIN);

  long potSum = 0; for (int i = 0; i < 8; i++) potSum += analogRead(GYRO_POT_PIN);
  smoothedPot = potSum / 8.0f;
  currentTiltAngle = map(constrain((int)smoothedPot, 160, 3930), 160, 3930, -90, 90);
  lastTiltSoundAngle = currentTiltAngle;
  lastPotZone = (currentTiltAngle < -45) ? 1 : (currentTiltAngle > 45 ? 2 : 0);

  xTaskCreatePinnedToCore(encoderTask, "EncTask", 2048, NULL, 2, NULL, 0);
  setupBacklightPWM(); setBacklightPWM(200);
  setupAudioAndVibePWM();

  // Upper ST7789 (VSPI)
  tft.init(240, 240, SPI_MODE3);
  tft.setSPISpeed(24000000);
  tft.fillScreen(ST77XX_BLACK);

  // Lower ST7735S (HSPI) - clean reset + 8MHz init
  pinMode(TFT2_RES, OUTPUT);
  digitalWrite(TFT2_RES, HIGH); delay(20);
  digitalWrite(TFT2_RES, LOW);  delay(50);
  digitalWrite(TFT2_RES, HIGH); delay(150);

  hspi.begin(TFT2_SCK, -1, TFT2_MOSI, -1);
  tft2.initR(INITR_BLACKTAB);
  tft2.setSPISpeed(8000000);
  tft2.fillScreen(ST77XX_BLACK);

  setOrientation(lastPotZone);

  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASS);
  int tries = 0; while (WiFi.status() != WL_CONNECTED && tries < 20) { delay(400); tries++; }
  String ipDisplay;
  if (WiFi.status() == WL_CONNECTED) {
    ipDisplay = WiFi.localIP().toString();
    configTime(3 * 3600, 0, "pool.ntp.org", "time.google.com");
    ntpEnabled = true;
  } else {
    WiFi.mode(WIFI_AP); WiFi.softAP("SmartClock-Proto", "12345678");
    ipDisplay = WiFi.softAPIP().toString();
  }
  MDNS.begin("smartclock");

  tft.setTextColor(0xFD20); tft.setTextSize(2); tft.setCursor(32, 80); tft.print(devName);
  tft.setTextColor(0x07FF); tft.setCursor(42, 120); tft.print(ipDisplay);
  tft2.setTextColor(0xFD20); tft2.setTextSize(1); tft2.setCursor(18, 65); tft2.print("LOWER MATRIX OK");
  tft2.setTextColor(0x07FF); tft2.setCursor(18, 85); tft2.print(ipDisplay);
  Serial.println("Clock [" + String(devName) + "] IP: " + ipDisplay);
  delay(2000);

  server.on("/", handleRoot); server.on("/ping", handlePing); server.on("/set_name", HTTP_POST, handleSetName);
  server.on("/cmd", handleCmd); server.on("/status", handleStatus); server.on("/get_studio", handleGetStudio);
  server.on("/test_sfx", HTTP_POST, handleTestSfx); server.on("/save_sfx", HTTP_POST, handleSaveSfx);
  server.on("/test_vibe", HTTP_POST, handleTestVibe); server.on("/save_vibe", HTTP_POST, handleSaveVibe);
  server.on("/save_wav", HTTP_POST, handleSaveWav);
  server.on("/save_app", HTTP_POST, handleSaveApp); server.on("/del_app", handleDelApp);
  server.on("/save_code", HTTP_POST, handleSaveCode); server.on("/del_code", handleDelCode);
  server.on("/get_anim", handleGetAnim); server.on("/save_anim", HTTP_POST, handleSaveAnim); server.on("/del_anim", handleDelAnim);
  server.onNotFound([]() { if (server.method() == HTTP_OPTIONS) { sendCORS(); server.send(204, "text/plain", ""); } else reply(404, "text/plain", "Not found"); });
  server.begin();

  drawUpperUI(true);
  drawLowerUI(true);
  needsFullRedraw = false;
  lowerNeedsFullRedraw = false;
  lastSecondTick = millis();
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
        volChangedWhileHeld = true; holdTriggered = true;
        masterVol = constrain(masterVol + dir * 10, 0, 100);
        playSound(1, true); drawVolumeOSD();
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

  if (volOsdActive && millis() >= volOsdUntil) { volOsdActive = false; needsFullRedraw = true; flushDraw(); }

  uint8_t up = activeUpperPill();
  if (screenOn && !volOsdActive && up >= 18 && (up - 18) < animIdx.count && upAnimPlaying) {
    int ai = up - 18; unsigned long iv = 1000 / max(1, (int)animIdx.items[ai].fps);
    if (millis() - lastUpAnimTick >= iv) { lastUpAnimTick = millis(); upAnimFrame = (upAnimFrame + 1) % max(1, (int)animIdx.items[ai].len); drawSavedAnimOnRound(ai, upAnimFrame, false); }
  }

  uint8_t lp = activeLowerPill();
  if (screenOn && lp >= 6) {
    int fps = (lp >= 8 && lp < 14 && (lp - 8) < animIdx.count) ? max(1, (int)animIdx.items[lp - 8].fps) : 4;
    if (millis() - lastLoAnimTick >= (unsigned long)(1000 / fps)) { lastLoAnimTick = millis(); loAnimFrame++; drawLowerUI(false); }
  }

  if (millis() - lastSecondTick >= 1000) {
    lastSecondTick += 1000;
    struct tm ti;
    if (ntpEnabled && getLocalTime(&ti, 10)) { clockHour = ti.tm_hour; clockMin = ti.tm_min; clockSec = ti.tm_sec; clockDow = ti.tm_wday; clockDate = ti.tm_mday; }
    else { if (++clockSec >= 60) { clockSec = 0; if (++clockMin >= 60) { clockMin = 0; clockHour = (clockHour + 1) % 24; } } }

    if (pomoRunning && pomoSecondsLeft > 0 && --pomoSecondsLeft == 0) {
      pomoRunning = false; pomoIsBreak = !pomoIsBreak;
      pomoSecondsLeft = (pomoIsBreak ? pomoBreakMinutes : pomoSetMinutes) * 60;
      if (up == 3) needsFullRedraw = true;
      playSound(3);
    }
    if (swRunning) swSeconds++;
    if (chessRunning && !chessTimeUp) {
      if (chessTurn == 0 && chessWhiteSec > 0) chessWhiteSec--; else if (chessTurn == 1 && chessBlackSec > 0) chessBlackSec--;
      if (chessWhiteSec == 0 || chessBlackSec == 0) { chessRunning = false; chessTimeUp = true; if (up == 5) needsPartialRedraw = true; playSound(3); }
    }
    if (eggRunning && eggSecondsLeft > 0 && --eggSecondsLeft == 0) { eggRunning = false; if (up == 6) needsPartialRedraw = true; playSound(3); }
    if (up == 7 && breathRunning) breathTick = (breathTick + 1) % 16;

    for (int i = 0; i < store.count; i++) {
      if (store.apps[i].type == 0 && custRun[i] && custVal[i] > 0 && --custVal[i] == 0) { custRun[i] = false; if (up == 8 + i) needsPartialRedraw = true; playSound(3); }
    }
    tickCodePills();

    if (!volOsdActive) {
      drawUpperUI(needsFullRedraw);
      drawLowerUI(needsFullRedraw || lowerNeedsFullRedraw);
      needsFullRedraw = false; needsPartialRedraw = false; lowerNeedsFullRedraw = false;
    }
  }
}