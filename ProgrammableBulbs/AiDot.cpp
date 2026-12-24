#include "AiDot.h"
#include "AiDotSocket.h"
#if __has_include("AiDotConfig.h")
#include "AiDotConfig.h"
#else
// The same sketch builds for LIFX-only installations.
namespace aidot {
constexpr char ConfigJson[] = "";
constexpr int64_t ConfigEpochMs = 0;
}
#endif

namespace aidot {
namespace {
constexpr char TracksKey[] = "aidot-map";
struct Binding {
  char id[49] = {};
  uint8_t track = 0;
};
}  // namespace

bool Lamps::load(Preferences &prefs) {
  // Only the device-to-track assignments come from Preferences. A build
  // without a header must never fall back to previously enrolled credentials.
  if (!ConfigJson[0]) return true;
  if (!config.parse(ConfigJson)) { config.count = 0; return false; }
  Binding saved[MaxDevices];
  if (!prefs.isKey(TracksKey) || prefs.getBytesLength(TracksKey)!=sizeof(saved) ||
      prefs.getBytes(TracksKey,saved,sizeof(saved))!=sizeof(saved)) return true;
  for (int i=0; i<count(); ++i)
    for (const auto &b : saved)
      if (!strncmp(b.id,id(i),sizeof(b.id)) && b.track<=room::MaxBulbs)
        list[i].track = b.track;
  return true;
}
bool Lamps::bind(Preferences &prefs, const char *deviceId, int track) {
  Binding saved[MaxDevices];
  int chosen = -1;
  for (int i=0; i<count(); ++i) {
    strcpy(saved[i].id,id(i));
    saved[i].track = list[i].track;
    if (!strcmp(id(i),deviceId)) chosen = i;
  }
  if (chosen<0 || track<0 || track>room::MaxBulbs) return false;
  saved[chosen].track = track;
  if (prefs.putBytes(TracksKey,saved,sizeof(saved))!=sizeof(saved)) return false;
  list[chosen].track = track;
  return true;
}
bool Lamps::mapped(const Player &player) const {
  for (int i=0; i<count(); ++i) {
    const Lamp &l = list[i];
    if (l.phase==Lamp::Online && l.track && l.track<=player.project.bulbCount) return true;
  }
  return false;
}
void Lamp::reset() {
  io::release(fd);
  phase = Offline;
  retryLogin = false;
  body.reset();
  length = received = 0;
  seq = 1;
  asc = 0;
  revision = 0;
}
void Lamps::disconnect() {
  io::release(udp);
  probes = 0;
  probeAt = 0;
  for (auto &l : list) {
    l.reset();
    l.retryAt = 0;
    l.ip = 0;
  }
}
void Lamps::scan(int64_t now) {
  probes = 3;
  probeAt = now;
  for (auto &l : list) l.retryAt = now;
}
void Lamps::retryAfterSync(int64_t now) {
  bool offline = false;
  for (int i=0; i<count(); ++i) {
    auto &l = list[i];
    if (l.phase==Lamp::Offline) {
      l.authError = false;
      offline = true;
    } else if (l.phase==Lamp::Login) {
      // This request already left with the previous time. Let a successful
      // login stand, but skip backoff once if the old timestamp was rejected.
      l.retryLogin = true;
    }
  }
  if (offline) scan(now);
}
void Lamps::discover(int64_t now, int64_t ms) {
  if (now>=probeAt) {
    int n = packet.discover(config.user,ms);
    if (!n || io::broadcast(udp,packet.bytes,n)!=n) ++failures;
    if (probes) --probes;
    probeAt = now+(probes ? 800 : 30000);
  }
  // Trust only the source address of a reply for an enrolled device.
  for (int j=0; udp>=0 && j<MaxDevices; ++j) {
    uint32_t ip = 0;
    int n = io::datagram(udp,packet.bytes,sizeof(packet.bytes),ip);
    if (n<=0) break;
    int i = discoveryIndex(packet.bytes,n,config);
    if (i<0 || list[i].phase==Lamp::Online || list[i].ip==ip) continue;
    list[i].reset();
    list[i].ip = ip;
    list[i].retryAt = now;
  }
}

// Read at most one frame per lamp per tick. Preserve split headers/bodies
// and leave coalesced responses in the socket for the next tick.
int Lamp::readReply(Reply &reply, const Device &d) {
  if (!length) {
    int n = io::readSome(fd,header+received,8-received);
    if (n<=0) return n;
    received+=n;
    if (received<8) return 0;
    if (header[0]!=0x1e || header[1]!=0xed || header[4] || header[5]) return -1;
    length = (header[6]<<8) | header[7];
    if (!length || length>MaxReply || length%16) return -1;
    body.reset(new (std::nothrow) uint8_t[length]);
    if (!body) return -1;
    received = 0;
  }
  int n = io::readSome(fd,body.get()+received,length-received);
  if (n<=0) return n;
  received+=n;
  if (received<length) return 0;
  bool ok = reply.read(body.get(),length,d);
  body.reset();
  length = received = 0;
  return ok ? 1 : -1;
}

bool Lamps::service(int i, Player &player, int64_t now, int64_t ms) {
  auto &l = list[i];
  const Device &d = config.devices[i];
  auto write = [&](int bytes) { return io::writeFrame(l.fd,packet.bytes,bytes); };
  if (l.phase==Lamp::Offline) {
    if (now<l.retryAt) return true;
    if (!l.ip) l.ip = io::address(d.ip);
    if (!l.ip) { l.retryAt = now+3000; return true; }
    l.fd = io::dial(l.ip);
    if (l.fd<0) return false;
    l.phase = Lamp::Connecting;
    l.deadline = now+4000;
    return true;
  }
  if (now>=l.deadline) return false;
  if (l.phase==Lamp::Connecting) {
    int ready = io::connected(l.fd);
    if (!ready) return true;
    if (ready<0 || !write(packet.login(config.user,d,ms))) return false;
    l.phase = Lamp::Login;
    l.deadline = now+4000;
    return true;
  }
  Reply reply;
  int result = l.readReply(reply,d);
  if (result<0) return false;
  if (result) {
    l.deadline = now+(d.legacy ? 30000 : 90000);
    if (l.phase==Lamp::Login) {
      if (reply.code!=200) { l.authError = true; return false; }
      l.asc = reply.asc+1;
      l.phase = Lamp::Online;
      l.failed = l.authError = l.retryLogin = false;
      l.pingAt = now;
      // Query state without changing power, including for unassigned lamps.
      return write(packet.action(config.user,d,ms,++l.seq,l.asc,
          d.legacy ? R"(["OnOff","Dimming","RGBW","CCT"])" : "[]",true));
    }
    if (reply.asc) l.asc = reply.asc;
    if (reply.code) {
      l.failed = reply.code!=200;
      if (l.failed) ++failures;
    }
  }
  if (l.phase!=Lamp::Online) return true;
  bool wanted = player.mode!=Player::Stopped && l.track && l.track<=player.project.bulbCount;
  if (!wanted && l.active) {
    if (!write(packet.action(config.user,d,ms,++l.seq,l.asc,R"({"OnOff":0})"))) return false;
    l.active = false;
    return true;
  }
  if (now>=l.pingAt) {
    l.pingAt = now+(d.legacy ? 10000 : 30000);
    if (!d.legacy) return write(packet.ping(d));
    return write(packet.action(config.user,d,ms,++l.seq,l.asc,R"(["OnOff","Dimming","RGBW","CCT"])",true));
  }
  if (!wanted || now-l.lastPaint<player.interval) return true;
  if (l.active && l.revision==player.revision && player.mode==Player::Paused) return true;
  // No queue. A slow lamp resumes with the current playhead, never a backlog.
  auto rgb = room::sample(player.project,l.track-1,player.position(now),player.dim).color;
  if (!write(packet.color(config.user,d,ms,++l.seq,l.asc,rgb))) return false;
  l.active = true;
  l.revision = player.revision;
  l.lastPaint = now;
  l.preview = rgb;
  return true;
}

void Lamps::tick(Player &player, int64_t now, int64_t unixMs) {
  if (!count()) return;
  // Start autonomously, then use the local browser's time once available.
  const int64_t ms = unixMs ? unixMs : ConfigEpochMs + now;
  if (!probeAt) scan(now);
  discover(now,ms);
  for (int i=0; i<count(); ++i) {
    if (service(i,player,now,ms)) continue;
    ++failures;
    auto &l = list[i];
    const bool retry = l.retryLogin;
    l.reset();
    if (retry) l.authError = false;
    l.retryAt = retry ? now : now+(l.authError ? 30000 : 5000);
  }
}
}  // namespace aidot
