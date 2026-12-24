// ELEGOO ESP-WROOM-32 | ESP32 Dev Module | 115200 baud
// See README.md for Wi-Fi configuration, uploads and mapping.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include "Settings.h"
#include "Panel.h"

// Use a private override in this sketch, or share LIFXTest's ignored credentials.
#if __has_include("WifiConfig.h")
#include "WifiConfig.h"
#elif __has_include("../LIFXTest/WifiConfig.h")
#include "../LIFXTest/WifiConfig.h"
#else
constexpr char WIFI_SSID[] = "";
constexpr char WIFI_PASSWORD[] = "";
#endif

Panel panel;
bool connected = false;
uint32_t lastAttempt = 0;
IPAddress address;

void joinNetwork() {
  lastAttempt = millis();
  Serial.println("Joining Wi-Fi...");
  WiFi.begin(WIFI_SSID,WIFI_PASSWORD);
}

void setup() {
  Serial.begin(115200);
  Serial.println("\nLED Room | Programmable Bulbs");
  if (!WIFI_SSID[0]) {
    Serial.println("Missing Wi-Fi settings. See README.md and WifiConfig.h.");
    return;
  }
  panel.begin();
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOST_NAME);
  joinNetwork();
}

void loop() {
  if (!WIFI_SSID[0]) { delay(1000); return; }
  bool ready = WiFi.status()==WL_CONNECTED && uint32_t(WiFi.localIP())!=0;
  if (connected && (!ready || address!=WiFi.localIP())) {
    Serial.println("Network changed. Waiting to rediscover bulbs.");
    panel.offline();
    MDNS.end();
    connected = false;
  }
  if (!ready) {
    if (millis()-lastAttempt>=20000) joinNetwork();
    delay(50);
    return;
  }
  if (!connected) {
    connected = true;
    address = WiFi.localIP();
    WiFi.setSleep(false);
    if (MDNS.begin(HOST_NAME)) {
      MDNS.addService("http","tcp",80);
      Serial.printf("Open http://%s.local/\n",HOST_NAME);
    }
    Serial.printf("Open http://%s/\n",address.toString().c_str());
    panel.online();
  }
  panel.tick();
  delay(2);
}
