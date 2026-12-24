#pragma once
#include <stddef.h>
#include <stdint.h>

// Portable playback core. No Arduino, Wi-Fi, filesystem or Qt dependencies.
namespace room {
constexpr int MaxGroups = 16, MaxBulbs = 64, MaxColors = 32;
constexpr size_t MaxBytes = 32768;
struct RGB { uint8_t r, g, b; };
struct HSBK { uint16_t hue, saturation, brightness, kelvin; };
HSBK convert(RGB color, uint16_t kelvin);

enum Timing { Synchronized, Staggered, Random, Individual };
struct Group {
  char name[193] = "Group 1";  // up to 48 UTF-8 code points
  RGB colors[MaxColors] = {{255,181,72},{40,231,180},{39,149,255},
                           {147,91,255},{255,71,157},{255,101,65}};
  RGB flashColors[MaxColors] = {{255,255,255}};
  int count = 6, flashCount = 1;
  bool cycle = true, smooth = true, pulse = false, sine = true;
  bool flashes = false, fade = false, preRoll = false;
  int transitionMs = 2000, pulseMs = 4000, minimum = 35, maximum = 100;
  int minGap = 1000, maxGap = 5000, flashMs = 120, flashLevel = 100;
  Timing timing = Synchronized;
  int delayMs = 500;
  uint32_t seed = 17;
};

struct Bulb {
  int group = 0;
  int64_t start = 0;
  // Derived cache. The current event also depends on the group's fixed seed.
  int64_t event = -1;
  int shift = 0, pick = 0;
};
struct Project {
  Group groups[MaxGroups];
  Bulb bulbs[MaxBulbs];
  int groupCount = 0, bulbCount = 0, brightness = 100;
  void schedule();
};

// Parse into an inactive Project. Returns nullptr on success.
const char *parse(Project &out, const char *json, size_t length);

struct Sample {
  RGB color;
  int edgeMs;  // time to the next start, flash edge or fade peak
  bool instant;
};
Sample sample(Project &project, int bulb, int64_t elapsedMs, int dim = 100);

struct Frame {
  RGB color;
  int fadeMs, nextMs;
};
// speed4 is the playback speed in quarter steps (4 = real time).
Frame frame(Project &project, int bulb, int64_t elapsedMs, int dim, int speed4, int interval);
}  // namespace room
