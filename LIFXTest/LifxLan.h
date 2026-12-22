#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <algorithm>
#include <esp_random.h>

// LIFX LAN protocol. Only GetService is broadcast. All writes include the
// specific bulb's serial number, even if another device now has its IP.
// https://lan.developer.lifx.com/docs/packet-contents
namespace Lifx {
constexpr uint16_t PORT = 56700;
constexpr int LIMIT = 12;
enum Message : uint16_t {
  GetService = 2, StateService = 3, SetPower = 21, Ack = 45,
  GetColor = 101, SetColor = 102, LightState = 107
};

inline uint16_t read16(const uint8_t *p) {
  return p[0] | (uint16_t(p[1]) << 8);
}
inline uint32_t read32(const uint8_t *p) {
  return read16(p) | (uint32_t(read16(p + 2)) << 16);
}
inline void put16(uint8_t *p, uint16_t n) {
  p[0] = uint8_t(n);
  p[1] = uint8_t(n >> 8);
}
inline void put32(uint8_t *p, uint32_t n) {
  put16(p, uint16_t(n));
  put16(p + 2, uint16_t(n >> 16));
}

struct Color {
  uint16_t hue, saturation, brightness, kelvin;
};

// Keep at most one pending command of each kind per light. A new command
// supersedes any unacknowledged old one, e.g. stopping a fade.
struct Pending {
  uint8_t bytes[49] = {};
  uint8_t attempts = 0;
  uint32_t sentAt = 0;
};

struct Light {
  IPAddress ip;
  uint8_t serial[6] = {};
  char label[33] = {};
  Color color = {};
  Pending power, paint;
};

class Lan {
  WiFiUDP udp;
  uint32_t source = 0;
  uint8_t sequence = 0;
  uint32_t scanStart = 0;
  unsigned probes = 0;

  void header(uint8_t *p, uint16_t size, Message type, const uint8_t *serial) {
    memset(p, 0, size);
    put16(p, size);
    put16(p + 2, type == GetService ? 0x3400 : 0x1400);
    put32(p + 4, source);
    if (serial) memcpy(p + 8, serial, 6);
    if (type == SetColor || type == SetPower) p[22] = 2;  // ack_required
    p[23] = sequence++;
    put16(p + 32, type);
  }

  bool send(IPAddress ip, const uint8_t *p) {
    const size_t size = read16(p);
    return udp.beginPacket(ip, PORT) && udp.write(p, size) == size && udp.endPacket();
  }

  void request(IPAddress ip, Message type, const uint8_t *serial) {
    uint8_t p[36];
    header(p, sizeof(p), type, serial);
    if (!send(ip, p)) Serial.println("Discovery send failed. Check Wi-Fi and type scan.");
  }

  void transmit(Light &light, Pending &cmd) {
    send(light.ip, cmd.bytes);
    cmd.sentAt = millis();
    ++cmd.attempts;
  }

  void retry(Light &light, Pending &cmd) {
    if (!cmd.attempts || millis() - cmd.sentAt < 300) return;
    if (cmd.attempts < 3) {
      transmit(light, cmd);
    } else {
      cmd.attempts = 0;
      Serial.printf("No %s acknowledgement from %s. Check power and type scan.\n",
                    read16(cmd.bytes + 32) == SetPower ? "power" : "color", light.label);
    }
  }

  void receive(IPAddress ip, const uint8_t *p, int n) {
    if (n < 36 || read16(p) != n || (read16(p + 2) & 0x0fff) != 1024 ||
        read32(p + 4) != source) return;
    const uint8_t *id = p + 8;
    const uint8_t zeros[6] = {};
    if (!memcmp(id, zeros, 6)) return;
    const uint16_t type = read16(p + 32);

    for (int i = 0; i < count; ++i) {
      Light &light = lights[i];
      if (memcmp(light.serial, id, 6)) continue;
      if (type == Ack && ip == light.ip) {
        if (p[23] == light.paint.bytes[23]) light.paint.attempts = 0;
        if (p[23] == light.power.bytes[23]) light.power.attempts = 0;
      }
      return;  // Already counted this serial.
    }
    if (!scanning) return;
    if (type == StateService && n >= 41 && p[36] == 1 && read32(p + 37) == PORT) {
      request(ip, GetColor, id);  // Only lights return LightState, which includes their app name.
    } else if (type == LightState && n >= 88 && count < LIMIT) {
      Light &light = lights[count++];
      light = Light{};
      light.ip = ip;
      memcpy(light.serial, id, 6);
      for (int i = 0; i < 32 && p[48 + i]; ++i) {
        const uint8_t c = p[48 + i];
        light.label[i] = c < 32 || c == 127 ? '?' : char(c);
      }
      if (!light.label[0]) strcpy(light.label, "Unnamed");
      light.color = {read16(p + 36), read16(p + 38), read16(p + 40), read16(p + 42)};
    }
  }

public:
  Light lights[LIMIT];
  int count = 0;
  bool scanning = false;

  void stop() {
    udp.stop();
    scanning = false;
    count = 0;
  }

  void scan() {
    stop();
    if (!udp.begin(56701)) {
      Serial.println("Cannot open UDP. Type scan to retry.");
      return;
    }
    source = esp_random() | 2U;  // LIFX reserves source IDs 0 and 1.
    scanning = true;
    scanStart = millis();
    probes = 0;
    Serial.println("Looking for LIFX lights...");
  }

  // True once when a scan finishes. The serial terminal stays responsive.
  bool poll() {
    if (!scanning && count == 0) return false;
    uint8_t p[88];
    for (int i = 0; i < 16 && udp.parsePacket() > 0; ++i) {
      int n = udp.read(p, sizeof(p));
      if (udp.available()) udp.clear();
      else receive(udp.remoteIP(), p, n);
    }
    if (scanning) {
      const uint32_t elapsed = millis() - scanStart;
      if (probes < 3 && elapsed >= probes * 800) {
        IPAddress broadcast = WiFi.localIP();
        IPAddress mask = WiFi.subnetMask();
        for (int i = 0; i < 4; ++i) broadcast[i] |= uint8_t(~mask[i]);
        request(broadcast, GetService, nullptr);
        ++probes;
      }
      if (elapsed >= 2400) {
        scanning = false;
        // Stable numbering for the same set of bulbs, regardless of reply order.
        std::sort(lights, lights + count, [](const Light &a, const Light &b) {
          return memcmp(a.serial, b.serial, 6) < 0;
        });
        return true;
      }
    }
    for (int i = 0; i < count; ++i) {
      retry(lights[i], lights[i].power);
      retry(lights[i], lights[i].paint);
    }
    return false;
  }

  void power(Light &light, bool on) {
    if (!on) light.paint.attempts = 0;  // Cancel retries of any in-progress fade.
    uint8_t *p = light.power.bytes;
    header(p, 38, SetPower, light.serial);
    put16(p + 36, on ? 65535 : 0);
    light.power.attempts = 0;
    transmit(light, light.power);
  }

  void paint(Light &light, uint16_t brightness, uint32_t fadeMs) {
    uint8_t *p = light.paint.bytes;
    header(p, 49, SetColor, light.serial);
    put16(p + 37, light.color.hue);
    put16(p + 39, light.color.saturation);
    put16(p + 41, brightness);
    put16(p + 43, light.color.kelvin);
    put32(p + 45, fadeMs);
    light.paint.attempts = 0;
    transmit(light, light.paint);
  }
};
}  // namespace Lifx
