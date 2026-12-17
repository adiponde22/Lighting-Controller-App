
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Adafruit_NeoPixel.h>

// =====================================================
// CAE LIGHTING - GLOBAL 6000
// HT-HC33 V1.0 / ESP32-S3
// WS2815 LED STRIP - 144 LEDs
// =====================================================

// ---------------- Wi-Fi ACCESS POINT -----------------

const char* AP_SSID = "Global_6000_RGB";
const char* AP_PASSWORD = "12345678";

IPAddress localIP(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

WebServer server(80);
DNSServer dnsServer;

// ---------------- LED CONFIGURATION ------------------

#define LED_PIN 40
#define NUM_LEDS 144

Adafruit_NeoPixel strip(
  NUM_LEDS,
  LED_PIN,
  NEO_GRB + NEO_KHZ800
);

// Only the underglow strip is currently connected.
#define RAILS_START       0
#define RAILS_COUNT       0

#define UNDERGLOW_START   0
#define UNDERGLOW_COUNT   144

#define LOGO_LEFT_START   0
#define LOGO_LEFT_COUNT   0

#define LOGO_RIGHT_START  0
#define LOGO_RIGHT_COUNT  0

// ---------------- LIGHTING STATE --------------------

bool masterOn = true;

bool zoneRails = true;
bool zoneUnderglow = true;
bool zoneLogoLeft = true;
bool zoneLogoRight = true;

uint8_t brightness = 180;

uint8_t currentRed = 0;
uint8_t currentGreen = 136;
uint8_t currentBlue = 255;

// ---------------- COLOR HELPERS ---------------------

uint32_t currentColor() {
  return strip.Color(currentRed, currentGreen, currentBlue);
}

bool zoneEnabled(const char* zone) {
  if (strcmp(zone, "rails") == 0) return zoneRails;
  if (strcmp(zone, "underglow") == 0) return zoneUnderglow;
  if (strcmp(zone, "logoLeft") == 0) return zoneLogoLeft;
  if (strcmp(zone, "logoRight") == 0) return zoneLogoRight;

  return false;
}

void setZoneState(const char* zone, bool enabled) {
  if (strcmp(zone, "rails") == 0) zoneRails = enabled;
  if (strcmp(zone, "underglow") == 0) zoneUnderglow = enabled;
  if (strcmp(zone, "logoLeft") == 0) zoneLogoLeft = enabled;
  if (strcmp(zone, "logoRight") == 0) zoneLogoRight = enabled;
}

void renderZone(
  uint16_t start,
  uint16_t count,
  bool enabled
) {
  for (uint16_t i = start; i < start + count && i < NUM_LEDS; i++) {
    if (masterOn && enabled) {
      strip.setPixelColor(i, currentColor());
    } else {
      strip.setPixelColor(i, 0);
    }
  }
}

void updateLEDs() {
  strip.setBrightness(brightness);

  renderZone(RAILS_START, RAILS_COUNT, zoneRails);
  renderZone(UNDERGLOW_START, UNDERGLOW_COUNT, zoneUnderglow);
  renderZone(LOGO_LEFT_START, LOGO_LEFT_COUNT, zoneLogoLeft);
  renderZone(LOGO_RIGHT_START, LOGO_RIGHT_COUNT, zoneLogoRight);

  strip.show();
}

// ---------------- JSON STATUS -----------------------

String statusJSON() {
  String json = "{";

  json += "\"masterOn\":";
  json += masterOn ? "true" : "false";

  json += ",\"brightness\":";
  json += String(brightness);

  json += ",\"color\":\"#";
  char colorBuffer[7];
  sprintf(
    colorBuffer,
    "%02X%02X%02X",
    currentRed,
    currentGreen,
    currentBlue
  );
  json += colorBuffer;

  json += "\",\"zones\":{";

  json += "\"rails\":";
  json += zoneRails ? "true" : "false";

  json += ",\"underglow\":";
  json += zoneUnderglow ? "true" : "false";

  json += ",\"logoLeft\":";
  json += zoneLogoLeft ? "true" : "false";

  json += ",\"logoRight\":";
  json += zoneLogoRight ? "true" : "false";

  json += "}}";

  return json;
}

// ---------------- WEB PAGE ---------------------------

const char MAIN_page[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">

<title>CAE LIGHTING</title>

<style>
* {
  box-sizing: border-box;
}

body {
  margin: 0;
  padding: 20px;
  background: #080c14;
  color: white;
  font-family: Arial, sans-serif;
}

.container {
  max-width: 480px;
  margin: auto;
}

.header {
  text-align: center;
  padding: 20px 0;
}

.header h1 {
  color: #168cff;
  letter-spacing: 4px;
  margin-bottom: 5px;
}

.header p {
  color: #8492a6;
  letter-spacing: 2px;
  font-size: 12px;
}

.card {
  background: #111a29;
  border: 1px solid #24344d;
  border-radius: 14px;
  padding: 18px;
  margin-bottom: 15px;
}

h2 {
  font-size: 15px;
  color: #8dbfff;
  margin-top: 0;
}

button {
  background: #1c2a40;
  color: white;
  border: 1px solid #354966;
  padding: 13px;
  border-radius: 9px;
  cursor: pointer;
  font-size: 14px;
}

button.active {
  background: #087ce5;
  border-color: #168cff;
}

button:active {
  opacity: 0.7;
}

.master {
  width: 100%;
  font-size: 17px;
  font-weight: bold;
  padding: 17px;
}

.master.on {
  background: #087ce5;
}

.master.off {
  background: #5c2630;
}

.slider {
  width: 100%;
  accent-color: #168cff;
}

.value {
  color: #168cff;
  font-weight: bold;
  float: right;
}

.presets {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 9px;
}

.zones {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 9px;
}

.color-row {
  display: flex;
  align-items: center;
  gap: 15px;
}

input[type=color] {
  width: 65px;
  height: 45px;
  border: none;
  background: transparent;
  cursor: pointer;
}

.footer {
  text-align: center;
  color: #52627a;
  font-size: 11px;
  padding: 20px;
}
</style>
</head>

<body>

<div class="container">

  <div class="header">
    <h1>CAE LIGHTING</h1>
    <p>GLOBAL 6000 SIMULATOR</p>
  </div>

  <div class="card">
    <h2>MASTER CONTROL</h2>
    <button id="masterButton"
      class="master on"
      onclick="toggleMaster()">
      LIGHTING ON
    </button>
  </div>

  <div class="card">
    <h2>BRIGHTNESS <span class="value" id="brightnessValue">180</span></h2>
    <input class="slider"
      id="brightness"
      type="range"
      min="0"
      max="255"
      value="180"
      oninput="setBrightness(this.value)">
  </div>

  <div class="card">
    <h2>LIGHTING PRESETS</h2>

    <div class="presets">
      <button onclick="setPreset('blue')">CAE BLUE</button>
      <button onclick="setPreset('white')">WHITE</button>
      <button onclick="setPreset('night')">NIGHT</button>
      <button onclick="setPreset('showroom')">SHOWROOM</button>
      <button onclick="setPreset('demo')">DEMO</button>
    </div>
  </div>

  <div class="card">
    <h2>CUSTOM COLOR</h2>

    <div class="color-row">
      <input type="color"
        id="colorPicker"
        value="#0088ff"
        onchange="setColor(this.value)">

      <span id="colorLabel">#0088FF</span>
    </div>
  </div>

  <div class="card">
    <h2>LIGHTING ZONES</h2>

    <div class="zones">
      <button id="railsButton"
        onclick="toggleZone('rails')">
        RAILS ON
      </button>

      <button id="underglowButton"
        class="active"
        onclick="toggleZone('underglow')">
        UNDERGLOW ON
      </button>

      <button id="logoLeftButton"
        onclick="toggleZone('logoLeft')">
        LEFT LOGO ON
      </button>

      <button id="logoRightButton"
        onclick="toggleZone('logoRight')">
        RIGHT LOGO ON
      </button>
    </div>
  </div>

  <div class="footer">
    CAE LIGHTING SYSTEM<br>
    GLOBAL 6000
  </div>

</div>

<script>

let state = {
  masterOn: true,
  brightness: 180,
  color: "#0088ff",
  zones: {
    rails: true,
    underglow: true,
    logoLeft: true,
    logoRight: true
  }
};

async function api(endpoint, data = {}) {
  const response = await fetch(endpoint, {
    method: "POST",
    headers: {
      "Content-Type": "application/json"
    },
    body: JSON.stringify(data)
  });

  if (!response.ok) {
    throw new Error("Request failed");
  }

  return response.json();
}

function updateUI() {
  const master = document.getElementById("masterButton");

  master.textContent = state.masterOn
    ? "LIGHTING ON"
    : "LIGHTING OFF";

  master.className = state.masterOn
    ? "master on"
    : "master off";

  document.getElementById("brightness").value =
    state.brightness;

  document.getElementById("brightnessValue").textContent =
    state.brightness;

  document.getElementById("colorPicker").value =
    state.color;

  document.getElementById("colorLabel").textContent =
    state.color.toUpperCase();

  for (const zone in state.zones) {
    const button = document.getElementById(zone + "Button");
    const enabled = state.zones[zone];

    const labels = {
      rails: "RAILS",
      underglow: "UNDERGLOW",
      logoLeft: "LEFT LOGO",
      logoRight: "RIGHT LOGO"
    };

    button.textContent =
      labels[zone] + (enabled ? " ON" : " OFF");

    button.classList.toggle("active", enabled);
  }
}

async function toggleMaster() {
  state.masterOn = !state.masterOn;

  updateUI();

  try {
    await api("/api/master", {
      enabled: state.masterOn
    });
  } catch (error) {
    console.error(error);
  }
}

async function setBrightness(value) {
  state.brightness = Number(value);

  document.getElementById("brightnessValue").textContent =
    value;

  try {
    await api("/api/brightness", {
      brightness: Number(value)
    });
  } catch (error) {
    console.error(error);
  }
}

async function setColor(color) {
  state.color = color.toLowerCase();

  updateUI();

  try {
    await api("/api/color", {
      color: color
    });
  } catch (error) {
    console.error(error);
  }
}

async function setPreset(preset) {
  try {
    const result = await api("/api/preset", {
      preset: preset
    });

    applyState(result);
  } catch (error) {
    console.error(error);
  }
}

async function toggleZone(zone) {
  state.zones[zone] = !state.zones[zone];

  updateUI();

  try {
    const result = await api("/api/zone", {
      zone: zone,
      enabled: state.zones[zone]
    });

    applyState(result);
  } catch (error) {
    console.error(error);
  }
}

function applyState(data) {
  state = data;
  updateUI();
}

async function loadStatus() {
  try {
    const response = await fetch("/api/status");
    const data = await response.json();

    applyState(data);
  } catch (error) {
    console.error(error);
  }
}

window.onload = loadStatus;

</script>

</body>
</html>
)rawliteral";

// ---------------- API HANDLERS ----------------------

void sendStatus() {
  server.send(200, "application/json", statusJSON());
}

void handleMaster() {
  if (server.hasArg("plain")) {
    String body = server.arg("plain");

    masterOn = body.indexOf("\"enabled\":true") >= 0;
  }

  updateLEDs();
  sendStatus();
}

void handleBrightness() {
  if (server.hasArg("plain")) {
    String body = server.arg("plain");

    int index = body.indexOf("\"brightness\":");

    if (index >= 0) {
      int value = body.substring(index + 13).toInt();
      brightness = constrain(value, 0, 255);
    }
  }

  updateLEDs();
  sendStatus();
}

void handleColor() {
  if (server.hasArg("plain")) {
    String body = server.arg("plain");

    int index = body.indexOf('#');

    if (index >= 0 && body.length() >= index + 7) {
      String hex = body.substring(index + 1, index + 7);

      long color = strtol(hex.c_str(), NULL, 16);

      currentRed = (color >> 16) & 0xFF;
      currentGreen = (color >> 8) & 0xFF;
      currentBlue = color & 0xFF;
    }
  }

  updateLEDs();
  sendStatus();
}

void handlePreset() {
  if (server.hasArg("plain")) {
    String body = server.arg("plain");

    if (body.indexOf("\"blue\"") >= 0) {
      currentRed = 0;
      currentGreen = 136;
      currentBlue = 255;
    }
    else if (body.indexOf("\"white\"") >= 0) {
      currentRed = 255;
      currentGreen = 255;
      currentBlue = 255;
    }
    else if (body.indexOf("\"night\"") >= 0) {
      currentRed = 0;
      currentGreen = 26;
      currentBlue = 64;
    }
    else if (body.indexOf("\"showroom\"") >= 0) {
      currentRed = 255;
      currentGreen = 255;
      currentBlue = 255;
    }
    else if (body.indexOf("\"demo\"") >= 0) {
      currentRed = 0;
      currentGreen = 255;
      currentBlue = 255;
    }
  }

  updateLEDs();
  sendStatus();
}

void handleZone() {
  if (server.hasArg("plain")) {
    String body = server.arg("plain");

    String zone = "";

    if (body.indexOf("\"rails\"") >= 0) {
      zone = "rails";
    }
    else if (body.indexOf("\"underglow\"") >= 0) {
      zone = "underglow";
    }
    else if (body.indexOf("\"logoLeft\"") >= 0) {
      zone = "logoLeft";
    }
    else if (body.indexOf("\"logoRight\"") >= 0) {
      zone = "logoRight";
    }

    bool enabled = body.indexOf("\"enabled\":true") >= 0;

    if (zone.length() > 0) {
      setZoneState(zone.c_str(), enabled);
    }
  }

  updateLEDs();
  sendStatus();
}

// ---------------- ROUTES ----------------------------

void setupRoutes() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", MAIN_page);
  });

  server.on("/api/status", HTTP_GET, sendStatus);

  server.on("/api/master", HTTP_POST, handleMaster);
  server.on("/api/brightness", HTTP_POST, handleBrightness);
  server.on("/api/color", HTTP_POST, handleColor);
  server.on("/api/preset", HTTP_POST, handlePreset);
  server.on("/api/zone", HTTP_POST, handleZone);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });
}

// ---------------- SETUP -----------------------------

void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("================================");
  Serial.println("CAE LIGHTING SYSTEM");
  Serial.println("GLOBAL 6000");
  Serial.println("================================");

  strip.begin();
  strip.setBrightness(brightness);
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_AP);

  WiFi.softAPConfig(localIP, gateway, subnet);

  bool apStarted = WiFi.softAP(
    AP_SSID,
    AP_PASSWORD
  );

  if (apStarted) {
    Serial.println("Wi-Fi AP started");
    Serial.print("SSID: ");
    Serial.println(AP_SSID);

    Serial.print("IP address: ");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("Wi-Fi AP failed to start");
  }

  dnsServer.start(
    53,
    "*",
    localIP
  );

  setupRoutes();

  server.begin();

  Serial.println("Web server started");
  Serial.println("Open http://192.168.4.1");

  updateLEDs();
}

// ---------------- MAIN LOOP -------------------------

void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
}
