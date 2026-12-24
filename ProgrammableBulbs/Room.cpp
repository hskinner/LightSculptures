#include "Room.h"
#include <algorithm>
#include <cmath>

namespace room {
namespace {
// CPython random.Random(integer): initialize MT19937 with little-endian
// 32-bit seed words. Only the first draws (randint and randrange) are needed.
// One temporary generator on the stack, never one retained per bulb.
class PythonRandom {
  uint32_t mt[624];
  unsigned pos = 624;
  uint32_t draw() {
    if (pos == 624) {
      for (unsigned i = 0; i < 624; ++i) {
        uint32_t y = (mt[i] & 0x80000000U) | (mt[(i+1)%624] & 0x7fffffffU);
        mt[i] = mt[(i+397)%624] ^ (y >> 1) ^ ((y & 1) ? 0x9908b0dfU : 0);
      }
      pos = 0;
    }
    uint32_t x = mt[pos++];
    x ^= x >> 11;
    x ^= (x << 7) & 0x9d2c5680U;
    x ^= (x << 15) & 0xefc60000U;
    return x ^ (x >> 18);
  }
 public:
  PythonRandom(uint32_t low, uint64_t high) {
    uint32_t key[] = {low, uint32_t(high), uint32_t(high >> 32)};
    const int words = key[2] ? 3 : key[1] ? 2 : 1;
    mt[0] = 19650218U;
    for (int i = 1; i < 624; ++i)
      mt[i] = 1812433253U * (mt[i-1] ^ (mt[i-1] >> 30)) + i;
    int i = 1, j = 0;
    for (int k = 0; k < 624 + 623; ++k) {
      uint32_t x = mt[i-1] ^ (mt[i-1] >> 30);
      if (k < 624) {
        mt[i] = (mt[i] ^ (x * 1664525U)) + key[j] + j;
        j = (j + 1) % words;
      } else {
        mt[i] = (mt[i] ^ (x * 1566083941U)) - i;
      }
      if (++i == 624) { mt[0] = mt[623]; i = 1; }
    }
    mt[0] = 0x80000000U;
  }
  int below(unsigned n) {
    // Python uses n.bit_length() even for a power of two.
    uint32_t v;
    do { v = draw() >> __builtin_clz(n); } while (v >= n);
    return int(v);
  }
};

constexpr double Pi = 3.14159265358979323846;
struct Color {
  double r, g, b;
  Color(RGB c) : r(c.r), g(c.g), b(c.b) {}
  void scale(double x) { r *= x; g *= x; b *= x; }
  void mix(Color c, double a) {
    r += (c.r-r)*a; g += (c.g-g)*a; b += (c.b-b)*a;
  }
  RGB rounded(double master) const {
    // IEEE round-to-nearest-even, as in Python round().
    return {uint8_t(std::nearbyint(r*master/100)), uint8_t(std::nearbyint(g*master/100)),
            uint8_t(std::nearbyint(b*master/100))};
  }
};

void event(Bulb &b, const Group &g, int64_t index, int jitter) {
  if (b.event == index) return;
  PythonRandom rng(g.seed, index);
  b.shift = rng.below(jitter+1);
  b.pick = rng.below(g.flashCount);
  b.event = index;
}
}  // namespace

void Project::schedule() {
  int rank[MaxGroups] = {};
  int64_t longest[MaxGroups] = {};
  for (int i = 0; i < bulbCount; ++i) {
    Bulb &b = bulbs[i];
    const Group &g = groups[b.group];
    const int ordinal = rank[b.group]++;
    if (g.timing == Synchronized) b.start = 0;
    if (g.timing == Staggered) b.start = int64_t(ordinal) * g.delayMs;
    if (g.timing == Random) b.start = PythonRandom(ordinal, g.seed).below(g.delayMs+1);
    longest[b.group] = std::max(longest[b.group], b.start);
  }
  // Unmapped virtual bulbs affect the timing too.
  for (int i = 0; i < bulbCount; ++i) {
    Bulb &b = bulbs[i];
    if (groups[b.group].preRoll) b.start -= longest[b.group];
  }
}

Sample sample(Project &p, int bulb, int64_t elapsed, int dim) {
  Bulb &b = p.bulbs[bulb];
  const Group &g = p.groups[b.group];
  int64_t t = elapsed - b.start;
  if (t < 0) return {{0,0,0}, int(-t), true};
  int edge = INT32_MAX;
  bool instant = false;
  Color color(g.colors[0]);
  if (g.cycle && g.count > 1) {
    int a = (t / g.transitionMs) % g.count;
    double f = double(t % g.transitionMs) / g.transitionMs;
    if (g.smooth) f = f*f*(3-2*f);
    color = g.colors[a];
    color.mix(g.colors[(a+1)%g.count], f);
  }
  if (g.pulse) {
    double phase = double(t % g.pulseMs) / g.pulseMs;
    double wave = g.sine ? (1-std::cos(2*Pi*phase))/2 : 1-std::abs(2*phase-1);
    color.scale((g.minimum + wave*(g.maximum-g.minimum))/100);
  }
  if (g.flashes) {
    // First candidate whose *latest* possible end is still in the future.
    // Adjacent jitter windows never overlap. A seek costs at most two draws.
    int jitter = (g.maxGap-g.minGap)/2;
    int period = g.flashMs + g.minGap + jitter;
    int64_t index = t / period;
    if (!index || t % period >= jitter) ++index;
    event(b, g, index, jitter);
    int age = int(t - (index*period - g.flashMs + b.shift));
    if (age >= g.flashMs) {
      event(b, g, ++index, jitter);
      age = int(t - (index*period - g.flashMs + b.shift));
    }
    if (age < 0) {
      edge = -age;
    } else {
      edge = g.flashMs-age;
      if (g.fade && age < g.flashMs/2) edge = g.flashMs/2-age;
      instant = !g.fade;
      Color target(g.flashColors[b.pick]);
      target.scale(g.flashLevel/100.0);
      color.mix(target, g.fade ? std::sin(Pi*age/g.flashMs) : 1);
    }
  }
  return {color.rounded(p.brightness*dim/100.0), edge, instant};
}

Frame frame(Project &p, int bulb, int64_t elapsed, int dim, int speed4, int interval) {
  Sample now = sample(p, bulb, elapsed, dim);
  // Color sends stay on the selected cadence, even across flash edges.
  const int next = interval;
  if (now.instant) return {now.color, 0, next};
  // Fade toward a future sample, staying on this side of discontinuities.
  int ahead = std::min(now.edgeMs-1, next*speed4/4);
  return {sample(p, bulb, elapsed+ahead, dim).color, next, next};
}

HSBK convert(RGB c, uint16_t k) {
  int hi = std::max({c.r,c.g,c.b}), lo = std::min({c.r,c.g,c.b});
  int range = hi-lo;
  double hue = 0;
  if (range) {
    if (hi == c.r) hue = double(c.g-c.b)/range;
    else if (hi == c.g) hue = 2.0 + double(c.b-c.r)/range;
    else hue = 4.0 + double(c.r-c.g)/range;
    if (hue < 0) hue += 6;
  }
  return {uint16_t(std::lround(hue*65536/6)), uint16_t(hi ? (range*65535+hi/2)/hi : 0),
          uint16_t(hi*257), k};
}
}  // namespace room
