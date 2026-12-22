// ELEGOO ESP-WROOM-32 | Board: ESP32 Dev Module | Serial Monitor: 115200, Newline
// Connects on boot using WifiConfig.h. Try red, pulse on, white and pulse off.
// The bulbs stay in their lamps. No GPIO wiring.
#include <Arduino.h>
#include <atomic>
#include "WifiConfig.h"
#include "LifxLan.h"

constexpr uint16_t BRIGHTNESS = 52428;  // 80%
constexpr uint16_t WHITE_K = 4000;
constexpr uint32_t COLOR_CHANGE_MS = 200;
constexpr uint32_t HALF_PULSE_MS = 1500;

Lifx::Lan lan;
uint16_t pairMask = 0;
struct Pulse {
  bool active = false;
  bool dimming = false;
  uint32_t nextFade = 0;
} pulses[Lifx::LIMIT];

bool online = false;
uint32_t lastAttempt = 0;
std::atomic<bool> associated{false};
std::atomic<int> lastReason{0};

void wifiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
    associated = true;
    lastReason = 0;
    Serial.printf("Joined access point on channel %u. Waiting for DHCP...\n",
                  info.wifi_sta_connected.channel);
  } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    associated = false;
    int reason = info.wifi_sta_disconnected.reason;
    lastReason = reason;
    Serial.printf("Wi-Fi disconnected: %d %s\n", reason,
                  WiFi.STA.disconnectReasonName(wifi_err_reason_t(reason)));
  }
}

void wifiStatus() {
  int reason = lastReason.load();
  if (associated) Serial.println("Wi-Fi associated, waiting for an IP address via DHCP.");
  else if (reason) Serial.printf("Last Wi-Fi failure: %d %s\n", reason,
                               WiFi.STA.disconnectReasonName(wifi_err_reason_t(reason)));
  else Serial.println("Joining Wi-Fi...");
}

void checkNetwork() {
  Serial.println("Checking for the configured 2.4 GHz network...");
  int n = WiFi.scanNetworks();
  bool found = false;
  for (int i = 0; i < n; ++i) {
    if (WiFi.SSID(i) != WIFI_SSID) continue;
    found = true;
    Serial.printf("Network visible on channel %d at %d dBm.\n", int(WiFi.channel(i)), int(WiFi.RSSI(i)));
  }
  if (n < 0) Serial.println("Wi-Fi scan failed.");
  else if (!found) Serial.println("Configured name not visible in this scan. Trying to join anyway.");
  WiFi.scanDelete();
}

void help() {
  Serial.println(
    "\nLIFX USB test | 115200 baud | one command per line\n"
    "  status       List bulb numbers, names and pulse settings\n"
    "  scan         Refresh the list and stop pulsing\n"
    "  red orange yellow green blue indigo violet white   (pick one)\n"
    "  hue 175      Choose a hue from 0 to 359 degrees\n"
    "  pulse on     Fade down and up every 3 seconds\n"
    "  pulse off    Return to steady light\n"
    "  off / on     Switch off / restore the selected color\n"
    "  1 red        Prefix any light command with a bulb number\n"
    "  use 1 3      Choose a pair if more than two lights are found\n"
    "  help         Show these commands again");
}

void status() {
  if (!online) {
    wifiStatus();
    return;
  }
  Serial.printf("ESP32 at %s\n", WiFi.localIP().toString().c_str());
  if (lan.scanning) {
    Serial.println("Scan in progress. Wait for the bulb list.");
    return;
  }
  Serial.printf("Found %d LIFX light(s). * = selected for pair commands\n", lan.count);
  for (int i = 0; i < lan.count; ++i) {
    const auto &light = lan.lights[i];
    Serial.printf(" %c %d  %s  (%s)  pulse %s\n", pairMask & (1U << i) ? '*' : ' ',
                  i + 1, light.label, light.ip.toString().c_str(), pulses[i].active ? "on" : "off");
  }
  if (lan.count < 2) Serial.println("Check both wall switches and Wi-Fi, then type scan.");
  if (lan.count == 1) Serial.println("To test this light alone, try 1 red.");
  if (lan.count > 2 && !pairMask) Serial.println("Select two numbers first, e.g. use 1 3.");
  if (pairMask) Serial.println("Ready. Try red for both or 1 blue for light 1.");
}

void stopEffects() {
  for (int i = 0; i < lan.count; ++i) {
    auto &light = lan.lights[i];
    if (online && pulses[i].active) lan.paint(light, light.color.brightness, 0);
    pulses[i] = Pulse{};
  }
  pairMask = 0;
}

void connectWifi() {
  lastAttempt = millis();
  Serial.println("Connecting to Wi-Fi...");
  if (WiFi.begin(WIFI_SSID, WIFI_PASSWORD) == WL_CONNECT_FAILED)
    Serial.println("Wi-Fi driver could not start the connection.");
}

void pollWifi() {
  if (WiFi.status() != WL_CONNECTED) {
    if (online) {
      Serial.println("Wi-Fi lost. Pulsing stopped.");
      online = false;
      stopEffects();
      lan.stop();
      connectWifi();
    } else if (millis() - lastAttempt >= 20000) {
      wifiStatus();
      connectWifi();
    }
    return;
  }
  if (online) return;
  online = true;
  Serial.printf("Wi-Fi connected. Signal %d dBm.\n", int(WiFi.RSSI()));
  lan.scan();
}

// Each bulb performs a smooth hardware fade. The ESP32 only sends an update
// at each turning point, so a serial command can interrupt a fade immediately.
void pollPulses() {
  const uint32_t now = millis();
  for (int i = 0; i < lan.count; ++i) {
    Pulse &pulse = pulses[i];
    if (!pulse.active || int32_t(now - pulse.nextFade) < 0) continue;
    pulse.nextFade = now + HALF_PULSE_MS;
    pulse.dimming = !pulse.dimming;
    auto &light = lan.lights[i];
    uint16_t high = light.color.brightness;
    lan.paint(light, pulse.dimming ? high / 8 : high, HALF_PULSE_MS);
  }
}

int number(const char *s, int maximum) {
  if (!s || !*s) return -1;
  int n = 0;
  for (; *s; ++s) {
    if (*s < '0' || *s > '9') return -1;
    n = n * 10 + (*s - '0');
    if (n > maximum) return -1;
  }
  return n;
}

bool applyCommand(uint16_t mask, const char *verb, const char *arg) {
  static const struct { const char *name; int degrees; } colors[] = {
    {"red", 0}, {"orange", 30}, {"yellow", 60}, {"green", 120}, {"blue", 240},
    {"indigo", 265}, {"violet", 285}, {"white", 0}
  };
  bool pulseOn = !strcmp(verb, "pulse") && arg && !strcmp(arg, "on");
  bool pulseOff = !strcmp(verb, "pulse") && arg && !strcmp(arg, "off");
  bool off = !strcmp(verb, "off") && !arg;
  bool on = !strcmp(verb, "on") && !arg;
  int hue = !strcmp(verb, "hue") ? number(arg, 359) : -1;
  if (!arg) {
    for (const auto &c : colors) {
      if (!strcmp(verb, c.name)) hue = c.degrees;
    }
  }
  if (!pulseOn && !pulseOff && !on && !off && hue < 0) return false;

  const uint32_t now = millis();
  for (int i = 0; i < lan.count; ++i) {
    if (!(mask & (1U << i))) continue;
    auto &light = lan.lights[i];
    auto &color = light.color;
    Pulse &pulse = pulses[i];
    if (off) {
      pulse.active = false;
      lan.power(light, false);
    } else if (pulseOff) {
      if (pulse.active) lan.paint(light, color.brightness, COLOR_CHANGE_MS);
      pulse.active = false;
    } else {
      if (hue >= 0) {
        color.hue = uint16_t((uint32_t(hue) * 65536U) / 360U);
        color.saturation = strcmp(verb, "white") ? 65535 : 0;
        color.kelvin = WHITE_K;
        color.brightness = BRIGHTNESS;
      }
      if (!color.brightness) color.brightness = BRIGHTNESS;
      if (pulseOn) pulse.active = true;
      pulse.dimming = false;
      pulse.nextFade = now + COLOR_CHANGE_MS;
      lan.paint(light, color.brightness, COLOR_CHANGE_MS);
      lan.power(light, true);
    }
    Serial.printf("%d  %s  %s%s%s  (pulse %s)\n", i + 1, light.label,
                  verb, arg ? " " : "", arg ? arg : "", pulse.active ? "on" : "off");
  }
  return true;
}

void command(char *line) {
  for (char *p = line; *p; ++p) *p = tolower((unsigned char)*p);
  char *words[4] = {};
  int count = 0;
  for (char *w = strtok(line, " \t"); w && count < 4; w = strtok(nullptr, " \t"))
    words[count++] = w;
  if (!count) return;
  const char *first = words[0];
  if (count == 1) {
    if (!strcmp(first, "help") || !strcmp(first, "?")) return help();
    if (!strcmp(first, "status")) return status();
  }
  if (!online) return status();
  if (count == 1 && !strcmp(first, "scan")) {
    stopEffects();
    lan.scan();
    return;
  }
  if (lan.scanning || !lan.count) return status();
  if (count == 3 && !strcmp(first, "use")) {
    int a = number(words[1], lan.count);
    int b = number(words[2], lan.count);
    if (a > 0 && b > 0 && a != b) {
      pairMask = (1U << (a - 1)) | (1U << (b - 1));
      return status();
    }
    Serial.println("Choose two different numbers from status.");
    return;
  }
  int index = number(first, lan.count);
  int offset = (index > 0 || !strcmp(first, "both")) ? 1 : 0;
  uint16_t mask = index > 0 ? 1U << (index - 1) : pairMask;
  if (!mask) return status();
  if (count <= offset || count > offset + 2 ||
      !applyCommand(mask, words[offset], words[offset + 1]))
    Serial.println("Invalid command or bulb number. Type help or status.");
}

void pollSerial() {
  static char line[96];
  static size_t length = 0;
  while (Serial.available()) {
    int c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (length >= sizeof(line)) Serial.println("Line too long. Try again.");
      else if (length) {
        line[length] = 0;
        command(line);
      }
      memset(line, 0, sizeof(line));
      length = 0;
    } else if (length < sizeof(line)) {
      if (c == 8 || c == 127) {
        if (length) --length;
      } else if (c > 0) line[length++] = char(c);
    }
  }
}

void setup() {
  Serial.begin(115200);
  WiFi.persistent(false);  // Use the compiled credentials without saving a second copy.
  WiFi.setAutoReconnect(false);
  help();
  WiFi.onEvent(wifiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  checkNetwork();
  connectWifi();
}

void loop() {
  pollWifi();
  if (online) {
    if (lan.poll()) {
      pairMask = lan.count == 2 ? 3 : 0;
      status();
    }
    pollPulses();
  }
  pollSerial();
  delay(2);
}
