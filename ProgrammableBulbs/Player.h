#pragma once
#include "Room.h"

// Retain fractional time through speed changes. All lamps share the same
// monotonic clock, even when Wi-Fi drops or a bulb rejoins mid-scene.
struct Player {
  enum Mode { Stopped, Playing, Paused } mode = Stopped;
  room::Project project;
  char name[41] = {};
  int dim = 100, speed4 = 4, interval = 100;
  int64_t base4 = 0, epoch = 0;
  uint32_t revision = 0;

  static bool validInterval(int ms) {
    return ms==500 || ms==200 || ms==100 || ms==67 || ms==50;
  }

  int64_t ticks(int64_t now) const {
    return base4 + (mode==Playing ? (now-epoch)*speed4 : 0);
  }
  int64_t position(int64_t now) const { return ticks(now)/4; }
  void change(Mode next, int64_t now, bool rewind = false) {
    base4 = (rewind || next==Stopped) ? 0 : ticks(now);
    epoch = now;
    mode = next;
    ++revision;
  }
  void speed(int quarters, int64_t now) {
    change(mode,now);
    speed4 = quarters;
  }
};
