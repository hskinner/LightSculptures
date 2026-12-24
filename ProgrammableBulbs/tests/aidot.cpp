// In-memory LAN adapter for test_aidot.py. No Wi-Fi or real devices.
#include "../AiDot.h"
#include "../AiDotSocket.h"
#include "../Lamps.h"
#include <aes/esp_aes.h>
#include <cassert>
#include <deque>
#include <sys/time.h>

// These substitutes prevent the test from ever setting the host's clock.
static int uptimeMs;
static int64_t bootMs;
static bool failSet;
static int fakeSetTime(const timeval *tv, void *) {
  if (failSet) return -1;
  bootMs = int64_t(tv->tv_sec)*1000+tv->tv_usec/1000-uptimeMs;
  return 0;
}
static int fakeGetTime(timeval *tv, void *) {
  tv->tv_sec=(bootMs+uptimeMs)/1000;
  tv->tv_usec=(bootMs+uptimeMs)%1000*1000;
  return 0;
}
#define settimeofday fakeSetTime
#define gettimeofday fakeGetTime
#include "../ControllerClock.h"
#undef settimeofday
#undef gettimeofday
static ControllerClock wallClock;

using Bytes = std::vector<uint8_t>;
static std::deque<Bytes> outgoing[6];
static Bytes incoming[6];
static int blocked = -1;
static int sender;
namespace aidot::io {
void release(int &fd) {
  if (fd>=0) incoming[fd].clear();
  fd=-1;
}
int broadcast(int &fd, const uint8_t *packet, int size) {
  fd=0;
  outgoing[fd].emplace_back(packet,packet+size);
  return size;
}
int datagram(int fd, uint8_t *packet, int size, uint32_t &ip) {
  auto &q=incoming[fd];
  int n=std::min(size,int(q.size()));
  if (n) memcpy(packet,q.data(),n);
  q.clear();
  ip=sender;
  return n;
}
uint32_t address(const char *ip) { return *ip ? ip[strlen(ip)-1]-'0' : 0; }
int dial(uint32_t ip) { assert(ip>0 && ip<6); return ip; }
int connected(int fd) { return fd==blocked ? 0 : 1; }
int readSome(int fd, uint8_t *dst, int capacity) {
  auto &q=incoming[fd];
  int n=std::min(capacity,int(q.size()));
  if (n) memcpy(dst,q.data(),n);
  q.erase(q.begin(),q.begin()+n);
  return n;
}
bool writeFrame(int fd, const uint8_t *data, int size) {
  if (fd==blocked || !size) return false;
  outgoing[fd].emplace_back(data,data+size);
  return true;
}
}  // namespace aidot::io

static Player player;
static Preferences prefs;
static lifx::Lamps lifxNet;
static aidot::Lamps dots;

extern "C" {
void beginTest(Transform cb) {
  transformBlock=cb;
  // Older firmware used Preferences for credentials. Neither build may
  // silently use that record, even if it contains valid local data.
  const char old[] = R"({"user":"old","devices":[{"id":"old","label":"old","key":"old","password":null}]})";
  prefs.putBytes("aidot-v1",old,sizeof(old)-1);
  const char scene[] = R"({"groups":[{"colors":["#800000","#000080"],"curve":"Linear","transition_ms":1000}],"bulbs":[{}]})";
  assert(!room::parse(player.project,scene,sizeof(scene)-1));
  // Two pre-discovered LIFX bulbs on the same track.
  lifxNet.count=2;
  for (int i=0; i<2; ++i) {
    auto &lamp=lifxNet.list[i];
    lamp.binding.id[0]=i+1;
    lamp.seen=0;
    assert(lifxNet.bind(prefs,lamp,1));
  }
}
int valid(const char *json) {
  aidot::Config config;
  return config.parse(json);
}
int configured() { return dots.count(); }
const char *label(int i) { return dots.label(i); }
int assignLamp(const char *id) { return dots.bind(prefs,id,1); }
int mapping(int i) { return dots.list[i].track; }
void reboot() {
  dots.disconnect();
  for (auto &q : outgoing) q.clear();
  dots=aidot::Lamps{};
  wallClock=ControllerClock{};
  assert(dots.load(prefs));
  lifx::Lamps restored;
  restored.load(prefs);
  assert(restored.count==2 && restored.list[1].binding.track==1);
}
int ready() { return dots.mapped(player); }
int rejected(int i) { return dots.list[i].authError; }
void inject(int fd, int ip, const uint8_t *data, int n) {
  sender=ip;
  incoming[fd].insert(incoming[fd].end(),data,data+n);
}
int take(int fd, uint8_t *dst) {
  if (outgoing[fd].empty()) return 0;
  const auto &q=outgoing[fd].front();
  assert(q.size()<=1032);
  int n=q.size();
  memcpy(dst,q.data(),n);
  outgoing[fd].pop_front();
  return n;
}
void block(int fd) { blocked=fd; }
int syncClock(const char *epochMs,int now,int fail) {
  uptimeMs=now;
  failSet=fail;
  if (!wallClock.sync(epochMs)) return 0;
  dots.retryAfterSync(now);
  return 1;
}
int synced() { return wallClock.synchronized(); }
int elapsed(int now) { return player.position(now); }
int tick(int now) {
  uptimeMs=now;
  lifxNet.tick(player,now);
  dots.tick(player,now,wallClock.unixMs());
  int paints=0;
  for (auto &p:WiFiUDP::sent)
    if (lifx::read16(p.data()+32)==lifx::SetColor) ++paints;
  WiFiUDP::sent.clear();
  return paints;
}
void mode(int m,int now) { player.change(Player::Mode(m),now); }
void dim(int level) { player.dim=level; ++player.revision; }
void rate(int ms) {
  assert(Player::validInterval(ms));
  player.interval=ms;
  ++player.revision;
}
}
