#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <memory>
#include "AiDotProtocol.h"
#include "Player.h"

namespace aidot {
struct Lamp {
  enum Phase { Offline, Connecting, Login, Online } phase = Offline;
  int fd = -1, track = 0;
  uint32_t ip = 0, seq = 1, asc = 0, revision = 0;
  int64_t retryAt = 0, deadline = 0, pingAt = 0, lastPaint = -1000;
  room::RGB preview = {};
  bool active = false, failed = false, authError = false, retryLogin = false;
  uint8_t header[8] = {};
  int received = 0, length = 0;
  std::unique_ptr<uint8_t[]> body;
  int readReply(Reply &reply, const Device &d);
  void reset();
};

class Lamps {
  Config config;
  int udp = -1, probes = 0;
  int64_t probeAt = 0;
  Packet packet;
  void discover(int64_t now, int64_t ms);
  bool service(int i, Player &player, int64_t now, int64_t ms);
public:
  Lamp list[MaxDevices];
  unsigned failures = 0;
  int count() const { return config.count; }
  const char *id(int i) const { return config.devices[i].id; }
  const char *label(int i) const { return config.devices[i].label; }
  bool load(Preferences &prefs);
  bool bind(Preferences &prefs, const char *id, int track);
  bool mapped(const Player &player) const;
  void scan(int64_t now);
  void retryAfterSync(int64_t now);
  void disconnect();
  void tick(Player &player, int64_t now, int64_t unixMs);
};
}  // namespace aidot
