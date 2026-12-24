#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include "Player.h"
#include "LifxPacket.h"

namespace lifx {
constexpr int MaxLamps = 20;
struct Binding {
  uint8_t id[6] = {};
  uint8_t track = 0; // 1-based virtual bulb, zero disables output
};
struct Lamp {
  Binding binding;
  char serial[13] = {}, label[33] = {};
  IPAddress ip;
  int64_t seen = -1, due = 0, lastPaint = -1000, retryAt = 0;
  uint32_t revision = 0;
  int attempts = 0;
  uint8_t powerSeq = 0;
  bool active = false, pending = false, restore = false, powerFailed = false;
  room::RGB preview = {};
  bool online(int64_t now) const { return seen>=0 && now-seen < 35000; }
  // Reserve room in the color stream for discovery, power and retries.
  // The oldest of the last 20 sends must be at least a second old.
  int64_t sends[20] = {};
  int oldest = 0;
  void account(int64_t now) {
    sends[oldest] = now+1000;
    oldest = (oldest+1)%20;
  }
  bool canPaint(int64_t now, int interval) const {
    return now>=sends[oldest] && now-lastPaint>=interval;
  }
};

class Lamps {
  WiFiUDP socket;
  uint32_t source = 0;
  uint8_t seq = 0;
  int probes = 0;
  int64_t probeAt = 0, scanUntil = 0;
  bool ready = false;
  void send(IPAddress ip, const Packet &packet);
  void receive(IPAddress ip, uint8_t *p, int len, int64_t now);
  Lamp *add(const uint8_t *id, int64_t now);
  void output(Lamp &l, Player &player, int64_t now, int64_t position);
public:
  Lamp list[MaxLamps];
  int count = 0;
  unsigned failures = 0;
  void load(Preferences &prefs);
  bool bind(Preferences &prefs, Lamp &lamp, int number);
  Lamp *find(const char *serial);
  bool mapped(const Player &player, int64_t now) const;
  void disconnect();
  void scan(int64_t now);
  bool scanning(int64_t now) const { return now < scanUntil; }
  void tick(Player &player, int64_t now);
};
}  // namespace lifx
