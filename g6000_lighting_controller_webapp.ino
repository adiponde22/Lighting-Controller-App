
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

// =====================================
// HT-HC33 V1
// =====================================

const char* AP_SSID = "Global_6000_RGB";
const char* AP_PASSWORD = "12345678";

IPAddress localIP(192, 168, 4, 1);
IPAddress gateway(192, 168, 4, 1);
IPAddress subnet(255, 255, 255, 0);

WebServer server(80);
DNSServer dnsServer;

bool masterOn = true;
int brightness = 40;

bool railsOn = true;
bool underglowOn = true;
bool logoLeftOn = true;
bool logoRightOn = true;

String activeColor = "#0088ff";
String activePreset = "CAE Blue";

// =====================================
// WEBPAGE
// =====================================

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>CAE Lighting Control</title>

<style>
* { box-sizing:border-box; }

body {
  margin:0;
  padding:20px;
  background:#101923;
  color:white;
  font-family:Arial,sans-serif;
}

.container {
  max-width:600px;
  margin:auto;
}

h1 { color:#54baff; }

.card {
  background:#1b2a39;
  padding:18px;
  border-radius:12px;
  margin:15px 0;
}

button {
  border:0;
  padding:12px 18px;
  border-radius:8px;
  background:#1768a8;
  color:white;
  font-weight:bold;
  cursor:pointer;
  margin:4px;
}

button.off { background:#465363; }

input[type=range] { width:100%; }

input[type=color] {
  width:65px;
  height:40px;
  border:0;
  background:none;
}

.row {
  display:flex;
  justify-content:space-between;
  align-items:center;
  margin:12px 0;
}

.status { color:#55d99b; }
</style>
</head>

<body>
<div class="container">

<h1>CAE LIGHTING</h1>
<p>GLOBAL 6000 | SIMULATOR CONTROL</p>
<p class="status" id="status">Controller connected</p>

<div class="card">
<h3>Master Lighting</h3>
<button onclick="master(1)">MASTER ON</button>
<button class="off" onclick="master(0)">MASTER OFF</button>

<div class="row">
<span>Brightness</span>
<strong id="brightnessValue">40%</strong>
</div>

<input type="range" min="0" max="100" value="40"
oninput="brightness(this.value)">
</div>

<div class="card">
<h3>Lighting Presets</h3>
<button onclick="preset('CAE Blue')">CAE Blue</button>
<button onclick="preset('White')">White</button>
<button onclick="preset('Night')">Night</button>
<button onclick="preset('Showroom')">Showroom</button>
<button onclick="preset('Demo')">Demo</button>
</div>

<div class="card">
<h3>Lighting Zones</h3>

<div class="row">
<span>Simulator Rails</span>
<button onclick="zone('rails')">Toggle</button>
</div>

<div class="row">
<span>Underglow</span>
<button onclick="zone('underglow')">Toggle</button>
</div>

<div class="row">
<span>Left Logo Spotlight</span>
<button onclick="zone('logoLeft')">Toggle</button>
</div>

<div class="row">
<span>Right Logo Spotlight</span>
<button onclick="zone('logoRight')">Toggle</button>
</div>
</div>

<div class="card">
<h3>Custom Color</h3>
<input type="color" id="color" value="#0088ff"
onchange="setColor(this.value)">
</div>

</div>

<script>
async function command(url) {
  try {
    const r = await fetch(url);
    if (!r.ok) throw new Error("Request failed");
    document.getElementById("status").textContent =
      "Controller connected";
    return r.json();
  } catch(e) {
    document.getElementById("status").textContent =
      "Controller communication error";
  }
}

function master(v) {
  command("/api/master?on=" + v);
}

function brightness(v) {
  document.getElementById("brightnessValue").textContent =
    v + "%";
  command("/api/brightness?value=" + v);
}

function preset(v) {
  command("/api/preset?name=" + encodeURIComponent(v));
}

function zone(v) {
  command("/api/zone?name=" + v);
}

function setColor(v) {
  command("/api/color?hex=" +
    encodeURIComponent(v));
}
</script>

</body>
</html>
)rawliteral";

// =====================================
// API HANDLERS
// =====================================

void sendOK() {
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleMaster() {
  masterOn = server.arg("on").toInt() == 1;

  // TODO: Apply master state to LED hardware.

  sendOK();
}

void handleBrightness() {
  brightness = constrain(
    server.arg("value").toInt(), 0, 100);

  // TODO: Apply brightness to LED hardware.

  sendOK();
}

void handleColor() {
  String color = server.arg("hex");

  if (color.length() == 7 && color[0] == '#') {
    activeColor = color;
  }

  // TODO: Convert HEX to RGB and update LEDs.

  sendOK();
}

void handlePreset() {
  activePreset = server.arg("name");

  // TODO: Apply preset to lighting engine.

  sendOK();
}

void handleZone() {
  String zone = server.arg("name");

  if (zone == "rails") railsOn = !railsOn;
  if (zone == "underglow") underglowOn = !underglowOn;
  if (zone == "logoLeft") logoLeftOn = !logoLeftOn;
  if (zone == "logoRight") logoRightOn = !logoRightOn;

  // TODO: Apply zone state to hardware.

  sendOK();
}

void handleStatus() {
  String json = "{";
  json += "\"master\":" + String(masterOn ? "true" : "false");
  json += ",\"brightness\":" + String(brightness);
  json += ",\"rails\":" + String(railsOn ? "true" : "false");
  json += ",\"underglow\":" + String(underglowOn ? "true" : "false");
  json += ",\"color\":\"" + activeColor + "\"";
  json += "}";

  server.send(200, "application/json", json);
}

// =====================================
// SETUP
// =====================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("CAE Lighting Controller");

  WiFi.mode(WIFI_AP);

  WiFi.softAPConfig(localIP, gateway, subnet);

  bool started = WiFi.softAP(
    AP_SSID,
    AP_PASSWORD,
    1,       // Channel
    false,   // Broadcast SSID
    8        // Maximum clients
  );

  if (!started) {
    Serial.println("Wi-Fi AP failed!");
    return;
  }

  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());

  // Captive portal DNS
  dnsServer.start(53, "*", localIP);

  // Webpage
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", webpage);
  });

  // API
  server.on("/api/master", HTTP_GET, handleMaster);
  server.on("/api/brightness", HTTP_GET, handleBrightness);
  server.on("/api/color", HTTP_GET, handleColor);
  server.on("/api/preset", HTTP_GET, handlePreset);
  server.on("/api/zone", HTTP_GET, handleZone);
  server.on("/api/status", HTTP_GET, handleStatus);

  // Common captive portal probes
  server.on("/generate_204", HTTP_GET, []() {
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302, "text/plain", "");
  });

  server.on("/hotspot-detect.html", HTTP_GET, []() {
    server.send(200, "text/html", webpage);
  });

  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302, "text/plain", "");
  });

  server.begin();

  Serial.println("Web server started");
  Serial.println("Open http://192.168.4.1");
}

// =====================================
// MAIN LOOP
// =====================================

void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
}
