#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <NTPClient.h>
#include <WiFiUdp.h>

const char* ssid = "qwerty";
const char* password = "12345768";
const int GMTOffset = 7;

WebServer server(80);
Servo feeder;

WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", GMTOffset * 3600, 60000);

#define SERVO_PIN 12
#define SERVO_OPEN 30
#define SERVO_CLOSED 82

String schedulesJson = "{\"schedules\":[]}";
unsigned long lastCheck = 0;

void handleRoot() {
  File f = LittleFS.open("/index.html", "r");
  if (!f) {
    Serial.println("Failed to open /index.html");
    server.send(404, "text/plain", "File not found");
    return;
  }
  server.streamFile(f, "text/html");
  f.close();
}

void handlePing() {
  server.send(200, "text/plain", "ok");
}

void handleGetSchedules() {
  server.send(200, "application/json", schedulesJson);
}

void handlePostSchedules() {
  schedulesJson = server.arg("plain");
  server.send(200, "application/json", "{\"status\":\"saved\"}");
  Serial.println("Schedules updated: " + schedulesJson);
}

void handleDispense() {
  Serial.println("Dispense triggered!");

  String body = server.arg("plain"); // get raw JSON
  if(body.length() == 0){
    Serial.println("No body received!");
    server.send(400, "application/json", "{\"status\":\"error\",\"msg\":\"no body\"}");
    return;
  }

  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, body);
  if(err){
    Serial.println("JSON parse failed: " + String(err.c_str()));
    server.send(400, "application/json", "{\"status\":\"error\",\"msg\":\"invalid JSON\"}");
    return;
  }

  int ms = doc["duration_ms"] | 1000;
  Serial.println("Dispensing for " + String(ms) + " ms");

  feeder.write(SERVO_OPEN);
  delay(ms);
  feeder.write(SERVO_CLOSED);

  server.send(200, "application/json", "{\"status\":\"dispensed\"}");
}

int dayIndex(String day){
  if(day=="sun") return 0;
  if(day=="mon") return 1;
  if(day=="tue") return 2;
  if(day=="wed") return 3;
  if(day=="thu") return 4;
  if(day=="fri") return 5;
  if(day=="sat") return 6;
  return -1;
}

void checkSchedules() {
  timeClient.update();

  String now = timeClient.getFormattedTime();
  String currentHHMM = now.substring(0,5);

  time_t epoch = timeClient.getEpochTime();
  struct tm *ptm = gmtime(&epoch);
  int wday = ptm->tm_wday;

  StaticJsonDocument<512> doc;
  DeserializationError err = deserializeJson(doc, schedulesJson);
  if (err) {
    Serial.println("Failed to parse schedules JSON");
    return;
  }

  JsonArray arr = doc["schedules"];
  static String lastTriggered = "";

  for (JsonObject schedule : arr) {
    String schedTime = schedule["time"] | "";
    int duration = schedule["duration_ms"] | 1000;
    JsonArray days = schedule["days"];

    bool today = false;
    for (const char* d : days) {
      if(dayIndex(d) == wday){
        today = true;
        break;
      }
    }

    if(today && schedTime == currentHHMM && lastTriggered != schedTime){
      lastTriggered = schedTime;
      Serial.println("Scheduled dispense at " + schedTime + " for " + String(duration) + " ms");
      feeder.write(SERVO_OPEN);
      delay(duration);
      feeder.write(SERVO_CLOSED);
    }
  }

  if(currentHHMM != lastTriggered) lastTriggered = "";
}

void setup() {
  Serial.begin(115200);
  delay(100);

  feeder.attach(SERVO_PIN);
  feeder.write(SERVO_CLOSED);

  LittleFS.begin(true);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    Serial.print(".");
    delay(500);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected!");
    Serial.println("IP: " + WiFi.localIP().toString());
  } else {
    Serial.println("\nFailed to connect to WiFi.");
  }

  server.on("/", handleRoot);
  server.on("/api/ping", handlePing);
  server.on("/api/schedules", HTTP_GET, handleGetSchedules);
  server.on("/api/schedules", HTTP_POST, handlePostSchedules);
  server.on("/api/dispense", HTTP_POST, handleDispense);

  server.begin();
}

void loop() {
  server.handleClient();

  if (millis() - lastCheck > 1000) {
    lastCheck = millis();
    checkSchedules();
  }
}
