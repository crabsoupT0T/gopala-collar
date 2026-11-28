#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <HardwareSerial.h>
#include <TinyGPS++.h>
#include <DHT.h>

// ===================== WIFI CREDENTIALS =====================
const char* WIFI_SSID = "vivo Y300 5G";
const char* WIFI_PASS = "12345678";

// ===================== AI STUDIO API KEY =====================
const char* AI_STUDIO_API_KEY = "7uhujbkjvhcm";
const char* AI_STUDIO_URL = "https://gopala.ai.studio/api/sensor-data";

// ===================== PIN DEFINITIONS ======================
#define GPS_RX_PIN   16   // Connect to NEO-6M TX
#define GPS_TX_PIN   17   // Connect to NEO-6M RX (optional)
#define BUZZER_PIN   25   // Connect to MH-FMD Buzzer I/O
#define DHT_PIN       4   // Connect to DHT11 DAT
#define PIR_PIN      27   // Connect to HC-SR501 PIR OUT
#define LED_PIN       2   // ESP32 built-in LED

#define BUZZER_ON   LOW
#define BUZZER_OFF  HIGH
#define IS_PASSIVE_BUZZER false

// ===================== GEOFENCE SETTINGS ====================
double fenceCenterLat = 13.326900;
double fenceCenterLng = 77.126100;
double fenceRadiusM   = 100.0;
const double WARNING_BUFFER_M = 10.0;

// ===================== OBJECTS ==============================
HardwareSerial gpsSerial(2);
TinyGPSPlus gps;
DHT dht(DHT_PIN, DHT11);
WebServer server(80);
WiFiClientSecure secureClient;

// ===================== LIVE STATE ===========================
double currentLat = 13.326900;
double currentLng = 77.126100;
bool   gpsHasFix  = false;
int    satCount   = 0;
double speedKmph  = 0.0;
double distanceM  = 0.0;

float temperatureC = 0.0;
float humidityPct  = 0.0;
bool  dhtValid     = false;
bool  pirMotion    = false;

String zoneStatus      = "SAFE";
bool   wildAnimalAlert = false;
String detectedAnimal  = "NONE";
int    aiConfidence    = 0;
bool   manualAlarm     = false;

unsigned long lastDhtRead     = 0;
unsigned long lastSerialPrint = 0;
unsigned long lastBeepToggle  = 0;
unsigned long lastCloudSend   = 0;
bool          beepPhase       = false;

void setBuzzer(bool turnOn) {
  if (IS_PASSIVE_BUZZER) {
    if (turnOn) tone(BUZZER_PIN, 2500);
    else {
      noTone(BUZZER_PIN);
      digitalWrite(BUZZER_PIN, BUZZER_OFF);
    }
  } else {
    digitalWrite(BUZZER_PIN, turnOn ? BUZZER_ON : BUZZER_OFF);
  }
  digitalWrite(LED_PIN, turnOn ? HIGH : LOW);
}

void updateAlarmPattern() {
  unsigned long now = millis();
  if (wildAnimalAlert || manualAlarm) {
    if (now - lastBeepToggle >= 150) {
      lastBeepToggle = now;
      beepPhase = !beepPhase;
      setBuzzer(beepPhase);
    }
    return;
  }
  if (zoneStatus == "BREACH") {
    unsigned long interval = beepPhase ? 400 : 200;
    if (now - lastBeepToggle >= interval) {
      lastBeepToggle = now;
      beepPhase = !beepPhase;
      setBuzzer(beepPhase);
    }
    return;
  }
  if (zoneStatus == "WARNING") {
    unsigned long interval = beepPhase ? 200 : 1200;
    if (now - lastBeepToggle >= interval) {
      lastBeepToggle = now;
      beepPhase = !beepPhase;
      setBuzzer(beepPhase);
    }
    return;
  }
  if (beepPhase) beepPhase = false;
  setBuzzer(false);
}

String buildStatusJson() {
  bool alarmOn = (wildAnimalAlert || manualAlarm || zoneStatus == "BREACH" || zoneStatus == "WARNING");
  String json = "{";
  json += "\"online\":true,";
  json += "\"device\":\"GOPALA-ESP32\",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"lat\":" + String(currentLat, 6) + ",";
  json += "\"lng\":" + String(currentLng, 6) + ",";
  json += "\"gpsFix\":" + String(gpsHasFix ? "true" : "false") + ",";
  json += "\"satellites\":" + String(satCount) + ",";
  json += "\"speedKmph\":" + String(speedKmph, 1) + ",";
  json += "\"temperature\":" + String(temperatureC, 1) + ",";
  json += "\"humidity\":" + String(humidityPct, 1) + ",";
  json += "\"dhtOk\":" + String(dhtValid ? "true" : "false") + ",";
  json += "\"pirMotion\":" + String(pirMotion ? "true" : "false") + ",";
  json += "\"fenceCenterLat\":" + String(fenceCenterLat, 6) + ",";
  json += "\"fenceCenterLng\":" + String(fenceCenterLng, 6) + ",";
  json += "\"fenceRadiusM\":" + String(fenceRadiusM, 1) + ",";
  json += "\"distanceM\":" + String(distanceM, 1) + ",";
  json += "\"zoneStatus\":\"" + zoneStatus + "\",";
  json += "\"wildAnimalAlert\":" + String(wildAnimalAlert ? "true" : "false") + ",";
  json += "\"detectedAnimal\":\"" + detectedAnimal + "\",";
  json += "\"confidence\":" + String(aiConfidence) + ",";
  json += "\"alarmActive\":" + String(alarmOn ? "true" : "false");
  json += "}";
  return json;
}

void sendToAIStudio() {
  if (WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  http.begin(secureClient, AI_STUDIO_URL);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + String(AI_STUDIO_API_KEY));
  http.addHeader("x-api-key", AI_STUDIO_API_KEY);
  String payload = buildStatusJson();
  int httpCode = http.POST(payload);
  Serial.print("[AI Studio] HTTP ");
  Serial.println(httpCode);
  http.end();
}

void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "*");
}

void handleRoot() {
  sendCorsHeaders();
  String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>Gopala ESP32 Collar</title><style>body{font-family:Arial;padding:18px;max-width:480px;margin:auto;background:#f8fafc;}";
  html += ".card{background:#fff;padding:16px;border-radius:10px;box-shadow:0 2px 8px rgba(0,0,0,0.08);margin-bottom:14px;}";
  html += "a.btn{display:inline-block;padding:10px 16px;margin:4px 4px 4px 0;color:#fff;text-decoration:none;border-radius:6px;font-weight:bold;}";
  html += ".red{background:#dc2626;}.grn{background:#16a34a;}.blu{background:#2563eb;}</style></head><body>";
  html += "<h2>GOPALA ESP32 Collar</h2><div class='card'>";
  html += "<p><b>Zone Status:</b> " + zoneStatus + "</p>";
  html += "<p><b>GPS Fix:</b> " + String(gpsHasFix ? "LOCKED" : "SEARCHING") + " (" + String(satCount) + " sats)</p>";
  html += "<p><b>Location:</b> " + String(currentLat, 6) + ", " + String(currentLng, 6) + "</p>";
  html += "<p><b>Distance:</b> " + String(distanceM, 1) + " m / " + String(fenceRadiusM, 0) + " m</p>";
  html += "<p><b>Temp / Humidity:</b> " + String(temperatureC, 1) + " C / " + String(humidityPct, 1) + "%</p>";
  html += "<p><b>PIR Motion:</b> " + String(pirMotion ? "DETECTED" : "CLEAR") + "</p>";
  html += "<p><b>Wild Animal Alert:</b> " + String(wildAnimalAlert ? detectedAnimal + " (" + String(aiConfidence) + "%)" : "NONE") + "</p>";
  html += "</div><div class='card'>";
  html += "<a class='btn red' href='/alert?threat=1&animal=Leopard&confidence=95'>Test Wild Alert</a>";
  html += "<a class='btn grn' href='/alert?threat=0'>Stop Alarm</a>";
  html += "<a class='btn blu' href='/setfence?here=1'>Set Fence Here</a>";
  html += "<a class='btn blu' href='/status'>View JSON</a>";
  html += "</div></body></html>";
  server.send(200, "text/html", html);
}

void handleStatus() {
  sendCorsHeaders();
  server.send(200, "application/json", buildStatusJson());
}

void handleAlert() {
  sendCorsHeaders();
  int threat = server.hasArg("threat") ? server.arg("threat").toInt() : 0;
  if (threat == 1) {
    wildAnimalAlert = true;
    detectedAnimal  = server.hasArg("animal") ? server.arg("animal") : "Wild Animal";
    aiConfidence    = server.hasArg("confidence") ? server.arg("confidence").toInt() : 100;
  } else {
    wildAnimalAlert = false;
    manualAlarm     = false;
    detectedAnimal  = "NONE";
    aiConfidence    = 0;
    setBuzzer(false);
  }
  server.send(200, "application/json", buildStatusJson());
}

void handleAlarm() {
  sendCorsHeaders();
  int on = server.hasArg("on") ? server.arg("on").toInt() : 0;
  manualAlarm = (on == 1);
  if (!manualAlarm) {
    wildAnimalAlert = false;
    detectedAnimal  = "NONE";
    aiConfidence    = 0;
    setBuzzer(false);
  }
  server.send(200, "application/json", buildStatusJson());
}

void handleSetFence() {
  sendCorsHeaders();
  if (server.hasArg("here") && server.arg("here").toInt() == 1 && gpsHasFix) {
    fenceCenterLat = currentLat;
    fenceCenterLng = currentLng;
  } else {
    if (server.hasArg("lat")) fenceCenterLat = server.arg("lat").toDouble();
    if (server.hasArg("lng")) fenceCenterLng = server.arg("lng").toDouble();
  }
  if (server.hasArg("radius")) {
    double r = server.arg("radius").toDouble();
    if (r >= 5.0) fenceRadiusM = r;
  }
  server.send(200, "application/json", buildStatusJson());
}

void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, BUZZER_OFF);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PIR_PIN, INPUT);
  dht.begin();
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  secureClient.setInsecure();
  Serial.println("\n=== GOPALA SMART COLLAR (ESP32) ===");
  Serial.printf("Connecting to Wi-Fi: %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 40) {
    delay(500);
    Serial.print(".");
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    tries++;
  }
  digitalWrite(LED_PIN, LOW);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWi-Fi CONNECTED!");
    Serial.print("ESP32 IP ADDRESS: http://");
    Serial.println(WiFi.localIP());
    setBuzzer(true);  delay(100);
    setBuzzer(false); delay(100);
    setBuzzer(true);  delay(100);
    setBuzzer(false);
  } else {
    Serial.println("\nWi-Fi FAILED");
  }
  server.on("/",         HTTP_GET, handleRoot);
  server.on("/status",   HTTP_GET, handleStatus);
  server.on("/gps",      HTTP_GET, handleStatus);
  server.on("/alert",    HTTP_GET, handleAlert);
  server.on("/alarm",    HTTP_GET, handleAlarm);
  server.on("/setfence", HTTP_GET, handleSetFence);
  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) handleOptions();
    else {
      sendCorsHeaders();
      server.send(404, "text/plain", "Not Found");
    }
  });
  server.begin();
  Serial.println("HTTP Server started on port 80.");
}

void loop() {
  server.handleClient();
  while (gpsSerial.available() > 0) {
    gps.encode(gpsSerial.read());
  }
  if (gps.location.isValid() && gps.location.age() < 5000) {
    gpsHasFix  = true;
    currentLat = gps.location.lat();
    currentLng = gps.location.lng();
    satCount   = gps.satellites.isValid() ? gps.satellites.value() : 0;
    speedKmph  = gps.speed.isValid() ? gps.speed.kmph() : 0.0;
    distanceM = TinyGPSPlus::distanceBetween(currentLat, currentLng, fenceCenterLat, fenceCenterLng);
    if (distanceM > (fenceRadiusM + WARNING_BUFFER_M)) zoneStatus = "BREACH";
    else if (distanceM > fenceRadiusM) zoneStatus = "WARNING";
    else zoneStatus = "SAFE";
  } else {
    gpsHasFix = false;
    satCount  = gps.satellites.isValid() ? gps.satellites.value() : 0;
    zoneStatus = "SAFE";
  }
  pirMotion = (digitalRead(PIR_PIN) == HIGH);
  unsigned long now = millis();
  if (now - lastDhtRead >= 2500) {
    lastDhtRead = now;
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      temperatureC = t;
      humidityPct  = h;
      dhtValid     = true;
    } else {
      dhtValid = false;
    }
  }
  updateAlarmPattern();
  if (now - lastCloudSend >= 10000) {
    lastCloudSend = now;
    sendToAIStudio();
  }
  if (now - lastSerialPrint >= 3000) {
    lastSerialPrint = now;
    Serial.printf("IP: %s | Fix: %d (%d sats) | %.6f, %.6f | Dist: %.1fm [%s] | T: %.1fC H: %.0f%% | PIR: %d | AI: %s\n",
                  WiFi.localIP().toString().c_str(),
                  gpsHasFix, satCount, currentLat, currentLng,
                  distanceM, zoneStatus.c_str(),
                  temperatureC, humidityPct, pirMotion,
                  wildAnimalAlert ? detectedAnimal.c_str() : "NONE");
  }
}
