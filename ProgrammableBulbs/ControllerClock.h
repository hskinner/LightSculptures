#pragma once
#include <stdint.h>
#include <sys/time.h>

// Wall time is for AiDot protocol timestamps only. Playback, deadlines and
// rate limits always use esp_timer's monotonic clock.
class ControllerClock {
  bool synced = false;
public:
  bool synchronized() const { return synced; }

  bool sync(const char *value) {
    // Date.now() supplies Unix milliseconds. Reject seconds, signs, partial
    // numbers and implausible dates outside 2020 through 2099.
    int64_t ms = 0;
    for (int i=0; i<13; ++i) {
      if (value[i]<'0' || value[i]>'9') return false;
      ms = ms*10 + (value[i]-'0');
    }
    if (value[13] || ms<1577836800000LL || ms>=4102444800000LL) return false;
    timeval wall = {};
    wall.tv_sec = ms/1000;
    wall.tv_usec = (ms%1000)*1000;
    if (wall.tv_sec!=ms/1000 || settimeofday(&wall,nullptr)!=0) return false;
    synced = true;
    return true;
  }

  int64_t unixMs() const {
    timeval wall;
    if (!synced || gettimeofday(&wall,nullptr)!=0) return 0;
    return int64_t(wall.tv_sec)*1000+wall.tv_usec/1000;
  }
};
