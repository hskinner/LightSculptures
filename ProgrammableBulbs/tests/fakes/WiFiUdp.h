#pragma once
#include <deque>
#include <vector>
#include <algorithm>
struct WiFiUDP {
  using Bytes = std::vector<uint8_t>;
  static inline std::deque<Bytes> received, sent;
  static inline IPAddress sender = 6;
  IPAddress dest;
  int begin(int) { return 1; }
  void stop() {}
  int beginPacket(IPAddress address,int) { dest=address; return 1; }
  size_t write(const uint8_t *p,size_t n) { sent.emplace_back(p,p+n); return n; }
  int endPacket() { return 1; }
  int parsePacket() { return received.empty()?0:received.front().size(); }
  int read(uint8_t *dst,size_t size) {
    size_t count=std::min(size,received.front().size());
    memcpy(dst,received.front().data(),count);
    received.pop_front();
    return count;
  }
  bool available() { return false; }
  IPAddress remoteIP() { return sender; }
  void clear() {}
};
