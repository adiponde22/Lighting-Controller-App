// =====================================================
// CAE LIGHTING - GLOBAL 6000
// HT-HC33 V1.0 / ESP32-S3
// WS2815 LED STRIPS - up to 4 zones, one data pin each
//
// Libraries (Library Manager):
//   - Adafruit NeoPixel
//   - ArduinoJson  (version 7.x)
// Keep webpage.h in the same folder as this file.
// =====================================================

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_NeoPixel.h>
#include <esp_task_wdt.h>
#include "webpage.h"

// =====================================================
// USER CONFIGURATION
// =====================================================

// ---- Wi-Fi ----
const char* AP_SSID = "Global_6000_RGB";
// Factory password. The web UI warns until it is changed, and the new
// password is stored in flash. Also used as the OTA update password.
#define DEFAULT_AP_PASSWORD "12345678"
#define AP_CHANNEL      1
#define AP_MAX_CLIENTS  4

IPAddress localIP(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

// ---- Zones ----
// Each zone is its own strip on its own data pin. The values below are only
// the FACTORY DEFAULTS: pins and LED counts can be changed later from the
// "Zone setup" card in the web app (stored in flash, applied after restart).
//
// The ESP32-S3 has 4 RMT channels, which is why 4 zones is the practical
// limit with this driver. A zone with 0 LEDs is simply unused.
//
// !! Verify the default pins against the HT-HC33 pinout before wiring. !!
constexpr uint8_t ZONE_COUNT = 4;
constexpr uint16_t MAX_ZONE_LEDS = 600;     // per zone
constexpr uint16_t MAX_TOTAL_LEDS = 1024;   // all zones together (frame buffer size)

struct ZoneDef { const char* name; const char* label; int8_t pin; uint16_t count; };
const ZoneDef ZONE_DEFS[ZONE_COUNT] = {
  // name         label          pin  LEDs
  {"underglow",  "Underglow",    40,  144},
  {"rails",      "Rails",        41,    0},
  {"logoLeft",   "Left logo",    42,    0},
  {"logoRight",  "Right logo",    2,    0},
};

// GPIOs the app is allowed to offer for data lines. This list leaves out the
// ESP32-S3 flash/PSRAM pins (26-37), USB (19, 20), UART0 (43, 44) and the
// strapping pins (0, 3, 45, 46). Remove any pin your board uses for something
// else (for example the HaLow radio or a button).
const int8_t ALLOWED_PINS[] = {1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 38, 39, 40, 41, 42, 47, 48};

// ---- Brightness and power safety ----
// Absolute ceiling for the 0-255 brightness scale. The UI slider's 100% maps
// to this value, so no client can ever request more.
#define BRIGHTNESS_HARD_MAX      200
// Brightness used the first time the unit boots (percent of the ceiling).
#define DEFAULT_BRIGHTNESS_PCT   40
// After a brownout, crash or watchdog reset, boot at or below this percent
// until the user moves the brightness slider.
#define RECOVERY_BRIGHTNESS_PCT  25

// Software current limiter, applied to ALL zones together. Set MAX_LED_MA to
// your 12 V supply's rating minus about 20% headroom (5 A supply -> 4000). If your zones run from
// separate supplies this is conservative, which is safe.
// Check MA_PER_CHANNEL against your strip's datasheet: a WS2815 pixel draws
// roughly 25 mA total at 12 V with all three channels full on.
#define MAX_LED_MA          4000   // 5 A supply minus 20% headroom
#define MA_PER_CHANNEL      9
#define IDLE_MA_PER_LED     1

// Smooth brightness changes (units of the 0-255 scale per frame, ~50 fps).
#define RAMP_UP_PER_FRAME    4
#define RAMP_DOWN_PER_FRAME  12

#define FRAME_MS               20     // max ~50 frames per second
#define SAVE_DEBOUNCE_MS       2000   // wait this long after the last change before writing flash
#define WDT_TIMEOUT_SECONDS    8

// =====================================================
// TYPES AND STATE
// =====================================================

constexpr uint8_t NUM_SLOTS = 3;
constexpr uint8_t MAX_HEADS = 12;
constexpr uint8_t SETTINGS_VERSION = 3;

enum Effect : uint8_t {
  FX_SOLID, FX_COMET, FX_WATERFALL, FX_BREATHE, FX_RAINBOW, FX_SCANNER, FX_TWINKLE, FX_COUNT
};
const char* const FX_NAMES[FX_COUNT] = {
  "solid", "comet", "waterfall", "breathe", "rainbow", "scanner", "twinkle"
};

struct Rgb8 { uint8_t r, g, b; };

// How one zone looks (everything a scene remembers, apart from brightness).
struct Look {
  Rgb8 c1;                   // main color
  Rgb8 c2;                   // background color between moving lights
  uint8_t effect;
  uint8_t heads;             // heads for comet/waterfall, sparkles for twinkle
  uint8_t reverse;
  uint8_t mirror;
  uint8_t speed[FX_COUNT];   // 1..100, per effect
};

struct ZoneCfg {
  uint16_t count;            // LEDs on this zone (0 = unused)
  uint8_t on;
  uint8_t level;             // 0..100 trim, scales the global brightness down
  int8_t pin;
  Look look;
};

struct Settings {
  uint8_t ver;
  uint8_t masterOn;
  uint8_t brightnessPct;     // 0..100 of BRIGHTNESS_HARD_MAX
  ZoneCfg zone[ZONE_COUNT];
};

struct SlotZone { uint8_t on; uint8_t level; Look look; };
struct Slot { uint8_t used; SlotZone z[ZONE_COUNT]; };

WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

Settings cfg;
Slot slots[NUM_SLOTS];
String apPassword;
bool usingDefaultPassword = true;

Adafruit_NeoPixel* strips[ZONE_COUNT] = {};
uint16_t zoneOffset[ZONE_COUNT] = {};
uint16_t totalLeds = 0;

uint8_t recoveryCapPct = 100;        // <100 after an abnormal reset
uint8_t brightnessCurrent = 0;       // what is actually shown (ramps toward target)
uint32_t estimatedMa = 0;
bool powerLimited = false;

uint8_t frame[MAX_TOTAL_LEDS][3];
uint8_t prevFrame[MAX_TOTAL_LEDS][3];
uint8_t sparkle[MAX_TOTAL_LEDS];

uint32_t zoneStep[ZONE_COUNT] = {};
unsigned long zoneLastStep[ZONE_COUNT] = {};
unsigned long lastFrameMs = 0;
bool frameDirty = true;

bool savePending = false;
unsigned long saveDueAt = 0;
bool restartPending = false;
unsigned long restartAt = 0;

// =====================================================
// SETTINGS
// =====================================================

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool pinAllowed(int pin) {
  for (uint8_t i = 0; i < sizeof(ALLOWED_PINS); i++) if (ALLOWED_PINS[i] == pin) return true;
  return false;
}

Look defaultLook() {
  Look l;
  memset(&l, 0, sizeof(l));
  l.c1 = Rgb8{0, 136, 255};
  l.c2 = Rgb8{0, 0, 0};
  l.effect = FX_SOLID;
  l.heads = 1;
  for (uint8_t i = 0; i < FX_COUNT; i++) l.speed[i] = 50;
  return l;
}

void setDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.ver = SETTINGS_VERSION;
  cfg.masterOn = 1;
  cfg.brightnessPct = DEFAULT_BRIGHTNESS_PCT;
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    cfg.zone[i].count = ZONE_DEFS[i].count;
    cfg.zone[i].pin = ZONE_DEFS[i].pin;
    cfg.zone[i].on = 1;
    cfg.zone[i].level = 100;
    cfg.zone[i].look = defaultLook();
  }
}

void sanitizeLook(Look& l) {
  if (l.effect >= FX_COUNT) l.effect = FX_SOLID;
  l.heads = clampInt(l.heads, 1, MAX_HEADS);
  l.reverse = l.reverse ? 1 : 0;
  l.mirror = l.mirror ? 1 : 0;
  for (uint8_t i = 0; i < FX_COUNT; i++) l.speed[i] = clampInt(l.speed[i], 1, 100);
}

void sanitizeSettings() {
  cfg.masterOn = cfg.masterOn ? 1 : 0;
  cfg.brightnessPct = clampInt(cfg.brightnessPct, 0, 100);

  uint16_t total = 0;
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    ZoneCfg& z = cfg.zone[i];
    z.on = z.on ? 1 : 0;
    z.level = clampInt(z.level, 0, 100);
    sanitizeLook(z.look);
    if (z.count > MAX_ZONE_LEDS) z.count = MAX_ZONE_LEDS;

    // A zone that can't be driven safely is disabled rather than guessed at.
    if (z.count > 0) {
      if (!pinAllowed(z.pin)) z.count = 0;
      for (uint8_t j = 0; j < i; j++)
        if (cfg.zone[j].count > 0 && cfg.zone[j].pin == z.pin) z.count = 0;
      if (total + z.count > MAX_TOTAL_LEDS) z.count = 0;
    }
    total += z.count;
  }
}

void loadSettings() {
  prefs.begin("cae", false);

  Settings tmp;
  size_t n = prefs.getBytes("cfg", &tmp, sizeof(tmp));
  if (n == sizeof(tmp) && tmp.ver == SETTINGS_VERSION) cfg = tmp;
  else setDefaults();
  sanitizeSettings();

  for (uint8_t i = 0; i < NUM_SLOTS; i++) {
    String key = "scene" + String(i);
    size_t sn = prefs.getBytes(key.c_str(), &slots[i], sizeof(Slot));
    if (sn != sizeof(Slot)) memset(&slots[i], 0, sizeof(Slot));
    else for (uint8_t z = 0; z < ZONE_COUNT; z++) sanitizeLook(slots[i].z[z].look);
  }

  apPassword = prefs.getString("pw", DEFAULT_AP_PASSWORD);
  if (apPassword.length() < 8 || apPassword.length() > 63) apPassword = DEFAULT_AP_PASSWORD;
  usingDefaultPassword = apPassword.equals(DEFAULT_AP_PASSWORD);
}

void saveSettings() {
  prefs.putBytes("cfg", &cfg, sizeof(cfg));
  savePending = false;
}

// Call after any change: schedules a redraw and a debounced flash write.
void markChanged() {
  frameDirty = true;
  savePending = true;
  saveDueAt = millis() + SAVE_DEBOUNCE_MS;
}

void resetZoneEffect(uint8_t zi) {
  zoneStep[zi] = 0;
  zoneLastStep[zi] = millis();
  if (cfg.zone[zi].count > 0) memset(&sparkle[zoneOffset[zi]], 0, cfg.zone[zi].count);
}

void resetAllEffects() {
  for (uint8_t i = 0; i < ZONE_COUNT; i++) resetZoneEffect(i);
}

// =====================================================
// STRIPS
// =====================================================

// Creates one NeoPixel object per active zone and lays out the shared frame buffer.
void setupStrips() {
  uint16_t offset = 0;
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    zoneOffset[i] = offset;
    if (cfg.zone[i].count > 0) {
      strips[i] = new Adafruit_NeoPixel(cfg.zone[i].count, cfg.zone[i].pin, NEO_GRB + NEO_KHZ800);
      strips[i]->begin();
      strips[i]->setBrightness(255);   // brightness is handled in presentFrame()
      strips[i]->clear();
      strips[i]->show();
      Serial.printf("Zone %s: GPIO %d, %u LEDs\n", ZONE_DEFS[i].name, cfg.zone[i].pin, cfg.zone[i].count);
    }
    offset += cfg.zone[i].count;
  }
  totalLeds = offset;
  memset(prevFrame, 0xFF, sizeof(prevFrame));   // forces the first real frame to be sent
}

// =====================================================
// BRIGHTNESS (safety-critical path)
// =====================================================

// The only place a brightness percent becomes a hardware value.
uint8_t targetBrightness() {
  if (!cfg.masterOn) return 0;
  uint8_t pct = cfg.brightnessPct < recoveryCapPct ? cfg.brightnessPct : recoveryCapPct;
  return (uint8_t)(((uint32_t)pct * BRIGHTNESS_HARD_MAX) / 100);
}

// Ramps brightness toward the target, applies gamma and each zone's level,
// enforces the shared current budget on the finished frame, then pushes
// only the strips whose pixels changed.
void presentFrame() {
  uint8_t target = targetBrightness();
  if (brightnessCurrent < target) {
    uint8_t d = target - brightnessCurrent;
    brightnessCurrent += d < RAMP_UP_PER_FRAME ? d : RAMP_UP_PER_FRAME;
  } else if (brightnessCurrent > target) {
    uint8_t d = brightnessCurrent - target;
    brightnessCurrent -= d < RAMP_DOWN_PER_FRAME ? d : RAMP_DOWN_PER_FRAME;
  }

  uint32_t sum = 0;
  for (uint8_t zi = 0; zi < ZONE_COUNT; zi++) {
    if (!strips[zi]) continue;
    uint32_t scale = ((uint32_t)brightnessCurrent * cfg.zone[zi].level) / 100;   // 0..200
    for (uint16_t i = 0; i < cfg.zone[zi].count; i++) {
      uint8_t* px = frame[zoneOffset[zi] + i];
      for (uint8_t c = 0; c < 3; c++) {
        uint16_t v = Adafruit_NeoPixel::gamma8(px[c]);
        v = (v * scale) / 255;
        px[c] = (uint8_t)v;
        sum += v;
      }
    }
  }

  const uint32_t idle = (uint32_t)totalLeds * IDLE_MA_PER_LED;
  uint32_t channelMa = (sum * MA_PER_CHANNEL) / 255;
  uint32_t budget = MAX_LED_MA > idle ? MAX_LED_MA - idle : 0;
  powerLimited = false;

  if (channelMa > budget) {
    uint32_t scale = channelMa ? (budget * 256UL) / channelMa : 256;   // 0..256
    for (uint16_t i = 0; i < totalLeds; i++)
      for (uint8_t c = 0; c < 3; c++)
        frame[i][c] = (uint8_t)(((uint16_t)frame[i][c] * scale) >> 8);
    channelMa = budget;
    powerLimited = true;
  }
  estimatedMa = channelMa + idle;

  for (uint8_t zi = 0; zi < ZONE_COUNT; zi++) {
    if (!strips[zi]) continue;
    uint16_t off = zoneOffset[zi], cnt = cfg.zone[zi].count;
    if (memcmp(frame[off], prevFrame[off], (size_t)cnt * 3) == 0) continue;   // nothing changed here
    for (uint16_t i = 0; i < cnt; i++)
      strips[zi]->setPixelColor(i, Adafruit_NeoPixel::Color(frame[off + i][0], frame[off + i][1], frame[off + i][2]));
    strips[zi]->show();
    memcpy(prevFrame[off], frame[off], (size_t)cnt * 3);
  }
}

// =====================================================
// EFFECTS
// =====================================================

const uint16_t COMET_TAIL_LENGTH = 28;
const uint16_t WATERFALL_HEAD_LENGTH = 7;
const uint8_t  WATERFALL_BASE_LEVEL = 70;   // ~27% of the main color
const uint16_t SCANNER_TAIL_LENGTH = 10;

// 1 = slowest (100 ms per step), 100 = fastest (10 ms per step).
uint16_t stepIntervalMs(uint8_t speed) {
  return map(clampInt(speed, 1, 100), 1, 100, 100, 10);
}

uint8_t mix8(uint8_t a, uint8_t b, uint8_t level) {
  return (uint8_t)(a + ((int32_t)((int16_t)b - (int16_t)a) * level) / 255);
}

uint8_t cometLevel(const Look& L, uint32_t step, uint16_t idx, uint16_t n) {
  uint16_t best = 0;
  for (uint8_t h = 0; h < L.heads; h++) {
    uint16_t headPos = ((step % n) + ((uint32_t)h * n) / L.heads) % n;
    uint16_t behind = (headPos + n - idx) % n;
    if (behind < COMET_TAIL_LENGTH) {
      uint16_t level = ((COMET_TAIL_LENGTH - behind) * 255UL) / COMET_TAIL_LENGTH;
      if (level > best) best = level;
    }
  }
  return (uint8_t)best;
}

uint8_t waterfallLevel(const Look& L, uint32_t step, uint16_t idx, uint16_t n) {
  uint16_t level = WATERFALL_BASE_LEVEL;
  for (uint8_t h = 0; h < L.heads; h++) {
    uint16_t headPos = ((step % n) + ((uint32_t)h * n) / L.heads) % n;
    uint16_t behind = (headPos + n - idx) % n;
    uint16_t hl = WATERFALL_BASE_LEVEL;
    if (behind == 0) hl = 255;
    else if (behind < WATERFALL_HEAD_LENGTH)
      hl = 210 - ((behind - 1) * 140 / (WATERFALL_HEAD_LENGTH - 1));
    if (hl > level) level = hl;
  }
  return (uint8_t)level;
}

uint8_t scannerLevel(uint32_t step, uint16_t idx, uint16_t n) {
  uint16_t period = n > 1 ? 2 * n - 2 : 1;
  uint16_t p = step % period;
  uint16_t pos = p < n ? p : period - p;
  uint16_t d = idx > pos ? idx - pos : pos - idx;
  if (d >= SCANNER_TAIL_LENGTH) return 0;
  return (uint8_t)(((SCANNER_TAIL_LENGTH - d) * 255UL) / SCANNER_TAIL_LENGTH);
}

uint8_t breatheLevel(const Look& L) {
  uint32_t period = map(L.speed[FX_BREATHE], 1, 100, 8000, 1500);
  float phase = (float)(millis() % period) / (float)period;
  float v = (1.0f - cosf(phase * 6.2831853f)) * 0.5f;     // 0..1
  return (uint8_t)(15 + v * 240);                          // never fully off
}

void twinkleStep(uint8_t zi) {
  uint16_t off = zoneOffset[zi], cnt = cfg.zone[zi].count;
  for (uint16_t i = 0; i < cnt; i++) sparkle[off + i] = sparkle[off + i] > 30 ? sparkle[off + i] - 30 : 0;
  for (uint8_t h = 0; h < cfg.zone[zi].look.heads; h++) sparkle[off + random(cnt)] = 255;
}

void advanceEffects(unsigned long now) {
  for (uint8_t zi = 0; zi < ZONE_COUNT; zi++) {
    if (!strips[zi]) continue;
    const Look& L = cfg.zone[zi].look;
    if (L.effect == FX_SOLID || L.effect == FX_BREATHE) { zoneLastStep[zi] = now; continue; }

    uint16_t interval = stepIntervalMs(L.speed[L.effect]);
    if (now - zoneLastStep[zi] > 1000) zoneLastStep[zi] = now;   // don't fast-forward after a stall

    // A new interval simply applies on the next tick, so dragging the speed
    // slider never restarts or stutters the animation.
    while (now - zoneLastStep[zi] >= interval) {
      zoneLastStep[zi] += interval;
      zoneStep[zi]++;
      if (L.effect == FX_TWINKLE) twinkleStep(zi);
      frameDirty = true;
    }
  }
}

void renderZone(uint8_t zi) {
  const ZoneCfg& Z = cfg.zone[zi];
  if (!strips[zi] || !Z.on) return;

  const Look& L = Z.look;
  const uint32_t step = zoneStep[zi];
  const uint16_t count = Z.count;
  const uint16_t off = zoneOffset[zi];
  const uint16_t n = L.mirror ? (count + 1) / 2 : count;
  const uint8_t breathe = (L.effect == FX_BREATHE) ? breatheLevel(L) : 255;

  for (uint16_t i = 0; i < count; i++) {
    uint16_t idx = i;
    if (L.mirror && idx >= n) idx = count - 1 - idx;   // fold the strip so both halves match
    if (L.reverse) idx = n - 1 - idx;

    uint8_t r, g, b;
    if (L.effect == FX_RAINBOW) {
      uint16_t hue = (uint16_t)((step * 256UL + (uint32_t)idx * 65536UL / n) & 0xFFFF);
      uint32_t c = Adafruit_NeoPixel::ColorHSV(hue, 255, 255);
      r = (c >> 16) & 0xFF; g = (c >> 8) & 0xFF; b = c & 0xFF;
    } else {
      uint8_t level = 255;
      switch (L.effect) {
        case FX_COMET:     level = cometLevel(L, step, idx, n);     break;
        case FX_WATERFALL: level = waterfallLevel(L, step, idx, n); break;
        case FX_SCANNER:   level = scannerLevel(step, idx, n);      break;
        case FX_BREATHE:   level = breathe;                         break;
        case FX_TWINKLE:   level = sparkle[off + i];                break;
        default: break;
      }
      r = mix8(L.c2.r, L.c1.r, level);
      g = mix8(L.c2.g, L.c1.g, level);
      b = mix8(L.c2.b, L.c1.b, level);
    }
    frame[off + i][0] = r;
    frame[off + i][1] = g;
    frame[off + i][2] = b;
  }
}

void renderFrame() {
  memset(frame, 0, sizeof(frame));
  for (uint8_t zi = 0; zi < ZONE_COUNT; zi++) renderZone(zi);
  presentFrame();
}

// =====================================================
// JSON HELPERS
// =====================================================

bool readBody(JsonDocument& doc) {
  if (!server.hasArg("plain")) return false;
  return deserializeJson(doc, server.arg("plain")) == DeserializationError::Ok;
}

bool parseHex(const char* s, Rgb8& out) {
  if (!s || s[0] != '#' || strlen(s) != 7) return false;
  for (uint8_t i = 1; i < 7; i++) if (!isxdigit((unsigned char)s[i])) return false;
  long v = strtol(s + 1, NULL, 16);
  out = Rgb8{(uint8_t)((v >> 16) & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)(v & 0xFF)};
  return true;
}

String toHex(const Rgb8& c) {
  char buf[8];
  snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
  return String(buf);   // an Arduino String is always copied into the JSON document
}

int effectFromName(const char* name) {
  for (uint8_t i = 0; i < FX_COUNT; i++) if (strcmp(name, FX_NAMES[i]) == 0) return i;
  return -1;
}

void sendJson(int code, const String& body) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", body);
}

void sendError(int code, const char* msg) {
  sendJson(code, String("{\"error\":\"") + msg + "\"}");
}

void sendStatus() {
  JsonDocument doc;

  doc["master"] = (bool)cfg.masterOn;
  doc["brightness"] = cfg.brightnessPct;
  doc["capped"] = recoveryCapPct < 100 && cfg.brightnessPct > recoveryCapPct;

  JsonArray order = doc["order"].to<JsonArray>();
  JsonObject zones = doc["zones"].to<JsonObject>();
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    const ZoneCfg& Z = cfg.zone[i];
    const Look& L = Z.look;
    order.add(ZONE_DEFS[i].name);

    JsonObject z = zones[ZONE_DEFS[i].name].to<JsonObject>();
    z["label"] = ZONE_DEFS[i].label;
    z["pin"] = (int)Z.pin;
    z["count"] = Z.count;
    z["on"] = (bool)Z.on;
    z["level"] = Z.level;
    z["color"] = toHex(L.c1);
    z["color2"] = toHex(L.c2);
    z["effect"] = FX_NAMES[L.effect];
    z["heads"] = L.heads;
    z["reverse"] = (bool)L.reverse;
    z["mirror"] = (bool)L.mirror;
    JsonObject sp = z["speeds"].to<JsonObject>();
    for (uint8_t f = 0; f < FX_COUNT; f++) sp[FX_NAMES[f]] = L.speed[f];
  }

  JsonArray used = doc["slots"].to<JsonArray>();
  for (uint8_t i = 0; i < NUM_SLOTS; i++) used.add((bool)slots[i].used);

  JsonArray pins = doc["pins"].to<JsonArray>();
  for (uint8_t i = 0; i < sizeof(ALLOWED_PINS); i++) pins.add((int)ALLOWED_PINS[i]);
  doc["maxZoneLeds"] = MAX_ZONE_LEDS;
  doc["maxTotalLeds"] = MAX_TOTAL_LEDS;

  doc["ma"] = estimatedMa;
  doc["maxMa"] = MAX_LED_MA;
  doc["limited"] = powerLimited;
  doc["defaultPassword"] = usingDefaultPassword;

  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// =====================================================
// API HANDLERS
// =====================================================

void applyZonePatch(uint8_t zi, JsonObject p) {
  ZoneCfg& Z = cfg.zone[zi];
  Look& L = Z.look;

  if (p["on"].is<bool>()) Z.on = p["on"].as<bool>();
  if (p["level"].is<int>()) Z.level = clampInt(p["level"].as<int>(), 0, 100);

  Rgb8 c;
  if (p["color"].is<const char*>() && parseHex(p["color"].as<const char*>(), c)) L.c1 = c;
  if (p["color2"].is<const char*>() && parseHex(p["color2"].as<const char*>(), c)) L.c2 = c;

  if (p["effect"].is<const char*>()) {
    int e = effectFromName(p["effect"].as<const char*>());
    if (e >= 0 && e != L.effect) { L.effect = e; resetZoneEffect(zi); }
  }

  JsonObject sp = p["speeds"].as<JsonObject>();
  for (uint8_t i = 0; i < FX_COUNT; i++)
    if (sp[FX_NAMES[i]].is<int>()) L.speed[i] = clampInt(sp[FX_NAMES[i]].as<int>(), 1, 100);

  if (p["heads"].is<int>()) L.heads = clampInt(p["heads"].as<int>(), 1, MAX_HEADS);
  if (p["reverse"].is<bool>()) L.reverse = p["reverse"].as<bool>();
  if (p["mirror"].is<bool>()) L.mirror = p["mirror"].as<bool>();
}

// One endpoint for all live controls. Every key is optional, so the page
// only sends what changed. Per-zone changes go under "zones": {name: {...}}.
void handleSet() {
  JsonDocument doc;
  if (!readBody(doc)) { sendError(400, "bad json"); return; }

  if (doc["master"].is<bool>()) cfg.masterOn = doc["master"].as<bool>();

  if (doc["brightness"].is<int>()) {
    cfg.brightnessPct = clampInt(doc["brightness"].as<int>(), 0, 100);
    recoveryCapPct = 100;   // user took control after a recovery boot
  }

  JsonObject zs = doc["zones"].as<JsonObject>();
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    JsonObject z = zs[ZONE_DEFS[i].name].as<JsonObject>();
    if (!z.isNull() && cfg.zone[i].count > 0) applyZonePatch(i, z);
  }

  markChanged();
  sendStatus();
}

// Scenes remember every zone's look, level and on/off (never brightness).
void handleSlot() {
  JsonDocument doc;
  if (!readBody(doc)) { sendError(400, "bad json"); return; }

  int slot = doc["slot"] | -1;
  const char* op = doc["op"] | "";
  if (slot < 0 || slot >= NUM_SLOTS) { sendError(400, "bad slot"); return; }
  String key = "scene" + String(slot);

  if (strcmp(op, "save") == 0) {
    slots[slot].used = 1;
    for (uint8_t i = 0; i < ZONE_COUNT; i++) {
      slots[slot].z[i].on = cfg.zone[i].on;
      slots[slot].z[i].level = cfg.zone[i].level;
      slots[slot].z[i].look = cfg.zone[i].look;
    }
    prefs.putBytes(key.c_str(), &slots[slot], sizeof(Slot));
  } else if (strcmp(op, "load") == 0) {
    if (slots[slot].used) {
      for (uint8_t i = 0; i < ZONE_COUNT; i++) {
        cfg.zone[i].on = slots[slot].z[i].on ? 1 : 0;
        cfg.zone[i].level = clampInt(slots[slot].z[i].level, 0, 100);
        cfg.zone[i].look = slots[slot].z[i].look;
        sanitizeLook(cfg.zone[i].look);
      }
      resetAllEffects();
      markChanged();
    }
  } else if (strcmp(op, "clear") == 0) {
    memset(&slots[slot], 0, sizeof(Slot));
    prefs.putBytes(key.c_str(), &slots[slot], sizeof(Slot));
  } else {
    sendError(400, "bad op");
    return;
  }
  sendStatus();
}

// Change which pin and how many LEDs each zone has. Validated here, saved
// immediately, and applied by restarting (strips are created at boot).
void handleZoneSetup() {
  JsonDocument doc;
  if (!readBody(doc)) { sendError(400, "bad json"); return; }
  JsonObject zs = doc["zones"].as<JsonObject>();
  if (zs.isNull()) { sendError(400, "no zones given"); return; }

  uint16_t newCount[ZONE_COUNT];
  int8_t newPin[ZONE_COUNT];
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    newCount[i] = cfg.zone[i].count;
    newPin[i] = cfg.zone[i].pin;
    JsonObject z = zs[ZONE_DEFS[i].name].as<JsonObject>();
    if (z.isNull()) continue;
    if (z["pin"].is<int>()) newPin[i] = z["pin"].as<int>();
    if (z["count"].is<int>()) {
      int c = z["count"].as<int>();
      if (c < 0 || c > MAX_ZONE_LEDS) { sendError(400, "LED count is out of range for a zone"); return; }
      newCount[i] = c;
    }
  }

  uint32_t total = 0;
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    total += newCount[i];
    if (newCount[i] == 0) continue;
    if (!pinAllowed(newPin[i])) { sendError(400, "that pin is not available on this controller"); return; }
    for (uint8_t j = 0; j < i; j++)
      if (newCount[j] > 0 && newPin[j] == newPin[i]) { sendError(400, "two zones cannot share a pin"); return; }
  }
  if (total > MAX_TOTAL_LEDS) { sendError(400, "too many LEDs in total"); return; }

  bool changed = false;
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    if (cfg.zone[i].count != newCount[i] || (newCount[i] > 0 && cfg.zone[i].pin != newPin[i])) changed = true;
    cfg.zone[i].count = newCount[i];
    cfg.zone[i].pin = newPin[i];
  }

  if (!changed) { sendJson(200, "{\"ok\":true,\"restart\":false}"); return; }

  saveSettings();
  sendJson(200, "{\"ok\":true,\"restart\":true}");
  restartPending = true;
  restartAt = millis() + 1500;     // let the response reach the phone first
}

void handleWifi() {
  JsonDocument doc;
  if (!readBody(doc)) { sendError(400, "bad json"); return; }

  const char* pw = doc["password"] | "";
  size_t len = strlen(pw);
  if (len < 8 || len > 63) { sendError(400, "password must be 8-63 characters"); return; }

  prefs.putString("pw", pw);
  sendJson(200, "{\"ok\":true}");
  restartPending = true;
  restartAt = millis() + 1500;
}

void handleRedirect() {
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

void setupRoutes() {
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", MAIN_page); });
  server.on("/api/status", HTTP_GET, sendStatus);
  server.on("/api/set", HTTP_POST, handleSet);
  server.on("/api/slot", HTTP_POST, handleSlot);
  server.on("/api/zonesetup", HTTP_POST, handleZoneSetup);
  server.on("/api/wifi", HTTP_POST, handleWifi);

  // Captive-portal probes used by Android, iOS, Windows and Firefox.
  const char* probes[] = {
    "/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
    "/connecttest.txt", "/ncsi.txt", "/fwlink", "/canonical.html", "/success.txt"
  };
  for (const char* p : probes) server.on(p, HTTP_ANY, handleRedirect);

  server.onNotFound([]() {
    if (server.method() == HTTP_GET) handleRedirect();
    else server.send(404, "text/plain", "Not found");
  });
}

// =====================================================
// SETUP
// =====================================================

void setupWatchdog() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t wdt = { (uint32_t)WDT_TIMEOUT_SECONDS * 1000, 0, true };
  esp_task_wdt_reconfigure(&wdt);
#else
  esp_task_wdt_init(WDT_TIMEOUT_SECONDS, true);
#endif
  esp_task_wdt_add(NULL);
}

void clearAllStrips() {
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    if (strips[i]) { strips[i]->clear(); strips[i]->show(); }
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("CAE LIGHTING SYSTEM - GLOBAL 6000");

  esp_reset_reason_t rr = esp_reset_reason();
  if (rr == ESP_RST_BROWNOUT || rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT ||
      rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT) {
    recoveryCapPct = RECOVERY_BRIGHTNESS_PCT;
    Serial.println("Abnormal reset detected: brightness capped until adjusted.");
  }

  loadSettings();
  setupStrips();          // start dark; brightness ramps up from zero
  resetAllEffects();
  randomSeed(esp_random());

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(localIP, gateway, subnet);
  bool ok = WiFi.softAP(AP_SSID, apPassword.c_str(), AP_CHANNEL, 0, AP_MAX_CLIENTS);
  Serial.println(ok ? "Wi-Fi AP started" : "Wi-Fi AP failed to start");
  Serial.print("SSID: "); Serial.println(AP_SSID);
  Serial.print("IP address: "); Serial.println(WiFi.softAPIP());
  if (usingDefaultPassword) Serial.println("WARNING: factory Wi-Fi password in use.");

  dnsServer.start(53, "*", localIP);
  setupRoutes();
  server.begin();

  ArduinoOTA.setHostname("cae-lighting");
  ArduinoOTA.setPassword(apPassword.c_str());
  ArduinoOTA.onStart([]() {
    esp_task_wdt_delete(NULL);   // flashing blocks the loop for a while
    clearAllStrips();
  });
  ArduinoOTA.onError([](ota_error_t) { esp_task_wdt_add(NULL); });
  ArduinoOTA.begin();

  setupWatchdog();
  Serial.println("Open http://192.168.4.1");
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {
  esp_task_wdt_reset();
  dnsServer.processNextRequest();
  server.handleClient();
  ArduinoOTA.handle();

  unsigned long now = millis();
  advanceEffects(now);

  // Draw only when something changed, a continuous effect is running, or
  // brightness is still ramping. HTTP handlers never touch the strips.
  bool animating = (brightnessCurrent != targetBrightness());
  for (uint8_t zi = 0; zi < ZONE_COUNT && !animating; zi++)
    if (strips[zi] && cfg.zone[zi].look.effect == FX_BREATHE) animating = true;

  if ((frameDirty || animating) && now - lastFrameMs >= FRAME_MS) {
    lastFrameMs = now;
    frameDirty = false;
    renderFrame();
  }

  if (savePending && (long)(now - saveDueAt) >= 0) saveSettings();

  if (restartPending && (long)(now - restartAt) >= 0) {
    if (savePending) saveSettings();
    ESP.restart();
  }
}
