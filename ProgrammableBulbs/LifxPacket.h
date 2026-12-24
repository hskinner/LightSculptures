#pragma once
#include "Room.h"
#include <string.h>

// LIFX LAN v2. The target field contains six serial bytes followed by two zeros.
// See https://lan.developer.lifx.com/docs/packet-contents
namespace lifx {
constexpr uint16_t Port = 56700;
enum Message : uint16_t {
  GetService = 2, StateService = 3, SetPower = 21, Ack = 45,
  GetColor = 101, SetColor = 102, LightState = 107
};
inline uint16_t read16(const uint8_t *p) { return p[0] | (uint16_t(p[1]) << 8); }
inline uint32_t read32(const uint8_t *p) { return read16(p) | (uint32_t(read16(p+2)) << 16); }
inline void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v>>8; }
inline void put32(uint8_t *p, uint32_t v) { put16(p,v); put16(p+2,v>>16); }

struct Packet {
  uint8_t bytes[49] = {};
  Packet(Message type, uint32_t source, uint8_t seq, const uint8_t *id = nullptr) {
    put16(bytes, type==SetColor ? 49 : type==SetPower ? 38 : 36);
    put16(bytes+2, type==GetService ? 0x3400 : 0x1400);
    put32(bytes+4,source);
    if (id) memcpy(bytes+8,id,6);
    bytes[22] = type==SetPower ? 2 : 0;  // retry power, never replay stale frames
    bytes[23] = seq;
    put16(bytes+32,type);
  }
  void color(room::HSBK c, uint32_t fade) {
    put16(bytes+37,c.hue);
    put16(bytes+39,c.saturation);
    put16(bytes+41,c.brightness);
    put16(bytes+43,c.kelvin);
    put32(bytes+45,fade);
  }
  void power(bool on) { put16(bytes+36,on ? 65535 : 0); }
};

inline bool valid(const uint8_t *p, int len, uint32_t source) {
  const uint8_t zeros[6] = {};
  return len>=36 && read16(p)==len && (read16(p+2)&0xfff)==1024 &&
         read32(p+4)==source && memcmp(p+8,zeros,6)!=0;
}
}  // namespace lifx
