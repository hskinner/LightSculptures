#pragma once
#include <array>
struct IPAddress : std::array<uint8_t,4> {
  IPAddress(uint8_t d=0) : std::array<uint8_t,4>{192,168,1,d} {}
  std::string toString() const { return std::to_string(back()); }
};
struct Station {
  IPAddress localIP() { return 4; }
  IPAddress subnetMask() { return {0}; }
};
inline Station WiFi;
