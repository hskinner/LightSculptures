#pragma once
#include "Room.h"

// Wi-Fi protocol used by python-aidot 0.3.59. Never log raw packets
// or credentials. Only id and label belong in the web panel.
namespace aidot {
constexpr int MaxDevices = 4, MaxReply = 4096;
struct Device {
  char id[49] = {}, label[49] = {}, ip[16] = {};
  char password[160] = {};  // JSON-quoted once, including the surrounding quotes
  uint8_t key[32] = {};
  int keyBytes = 0;
  bool extended = false, legacy = false;
};

struct Config {
  char user[49] = {};
  int count = 0;
  Device devices[MaxDevices];
  bool parse(const char *json);
};

struct Reply {
  int code = 0;
  uint32_t asc = 0;
  bool read(uint8_t *body, int size, const Device &device);
};

struct Packet {
  // Scratch buffer shared across sessions. A UDP probe has no TCP header.
  uint8_t bytes[1032];
  int discover(const char *user, int64_t ms);
  int login(const char *user, const Device &device, int64_t ms);
  int ping(const Device &device);
  int action(const char *user, const Device &device, int64_t ms, uint32_t seq,
             uint32_t asc, const char *attributes, bool query=false);
  int color(const char *user, const Device &device, int64_t ms, uint32_t seq,
            uint32_t asc, room::RGB rgb);
private:
  int build(const Device *device, int type, const char *format, ...);
};

int discoveryIndex(uint8_t *body, int size, const Config &config);
}  // namespace aidot
