#include "Lamps.h"
#include "Settings.h"
#include <esp_random.h>

namespace lifx {
Lamp *Lamps::add(const uint8_t *id, int64_t now) {
  Lamp *l = nullptr;
  if (count < MaxLamps) l = &list[count++];
  else for (auto &old : list) {
    if (!old.binding.track && !old.online(now)) { l = &old; break; }
  }
  if (!l) return nullptr;
  *l = Lamp{};
  memcpy(l->binding.id,id,6);
  for (int i=0; i<6; ++i) snprintf(l->serial+2*i,3,"%02x",id[i]);
  return l;
}

void Lamps::load(Preferences &prefs) {
  Binding saved[MaxLamps];
  if (!prefs.isKey("bindings") || prefs.getBytesLength("bindings") != sizeof(saved) ||
      prefs.getBytes("bindings",saved,sizeof(saved)) != sizeof(saved)) return;
  for (auto &b : saved) {
    if (b.track && b.track<=room::MaxBulbs) add(b.id,0)->binding.track = b.track;
  }
}

bool Lamps::bind(Preferences &prefs, Lamp &lamp, int number) {
  Binding saved[MaxLamps];
  for (int i=0; i<count; ++i) {
    saved[i] = list[i].binding;
    if (&list[i]==&lamp) saved[i].track = number;
  }
  if (prefs.putBytes("bindings",saved,sizeof(saved))!=sizeof(saved)) return false;
  lamp.binding.track = number;
  return true;
}

Lamp *Lamps::find(const char *serial) {
  for (int i=0; i<count; ++i) if (!strcmp(list[i].serial,serial)) return &list[i];
  return nullptr;
}

bool Lamps::mapped(const Player &player, int64_t now) const {
  for (int i=0; i<count; ++i) {
    int track = list[i].binding.track;
    if (track && track<=player.project.bulbCount && list[i].online(now)) return true;
  }
  return false;
}

void Lamps::disconnect() {
  socket.stop();
  ready = false;
  probeAt = 0;
  for (int i=0; i<count; ++i) {
    list[i].seen = -1;
    list[i].pending = list[i].active = false;
  }
}

void Lamps::scan(int64_t now) {
  probes = 3;
  probeAt = now;
  scanUntil = now+2400;
}

void Lamps::send(IPAddress ip, const Packet &packet) {
  size_t n = read16(packet.bytes);
  if (!socket.beginPacket(ip,Port) || socket.write(packet.bytes,n)!=n || !socket.endPacket())
    ++failures;
}

void Lamps::receive(IPAddress ip, uint8_t *p, int len, int64_t now) {
  if (!valid(p,len,source)) return;
  uint16_t type = read16(p+32);
  auto id = p+8;
  Lamp *l = nullptr;
  for (int i=0; i<count; ++i) if (!memcmp(list[i].binding.id,id,6)) l = &list[i];
  if (type==StateService && len==41 && p[36]==1 && read32(p+37)==Port) {
    if (l) l->account(now);
    send(ip, Packet(GetColor,source,seq++,id));
    return;
  }
  if (type==Ack && l && ip==l->ip && l->pending && l->powerSeq==p[23]) {
    l->pending = false;
    l->seen = now;
  }
  if (type!=LightState || len!=88) return;
  if (!l) l = add(id,now);
  if (!l) return;
  if (!l->online(now) || ip!=l->ip) {
    l->active = l->pending = false;
    Serial.printf("Found %s at %s\n",l->serial,ip.toString().c_str());
  }
  l->seen = now;
  l->ip = ip;
  memcpy(l->label,p+48,32);
  l->label[32] = 0;
  // A bulb switched off during playback can rejoin at the current playhead.
  if (l->active && !l->pending && !read16(p+46)) l->active = false;
}

void Lamps::output(Lamp &l, Player &player, int64_t now, int64_t position) {
  const int track = l.binding.track;
  bool wanted = player.mode!=Player::Stopped && track && track<=player.project.bulbCount;
  if (!l.online(now)) return;
  bool changed = wanted!=l.active;
  if (changed) {
    l.active = wanted;
    l.powerFailed = false;
    l.pending = true;
    l.attempts = 0;
    l.retryAt = now;
    l.restore = false;
  }
  if (wanted && l.canPaint(now,player.interval) && (changed || l.revision!=player.revision || now>=l.due)) {
    int fade = 0, next = 1500;
    bool hold = player.mode==Player::Paused;
    auto current = room::sample(player.project,track-1,position,player.dim);
    if (changed || l.revision!=player.revision || hold || (l.restore && !current.instant)) {
      l.preview = current.color;
      if (!hold) next = player.interval;
    } else {
      auto frame = room::frame(player.project,track-1,position,player.dim,player.speed4,player.interval);
      l.preview = frame.color;
      fade = frame.fadeMs;
      next = frame.nextMs;
    }
    l.restore = current.instant;
    l.due = now+next;
    l.lastPaint = now;
    l.revision = player.revision;
    Packet paint(SetColor,source,seq++,l.binding.id);
    paint.color(room::convert(l.preview,WHITE_KELVIN),fade);
    send(l.ip,paint);
    l.account(now);
  }
  if (l.pending && now>=l.retryAt) {
    if (l.attempts>=3) {
      l.pending = false;
      l.powerFailed = true;
      ++failures;
    } else {
      l.powerSeq = seq++;
      Packet power(SetPower,source,l.powerSeq,l.binding.id);
      power.power(l.active);
      send(l.ip,power);
      l.account(now);
      ++l.attempts;
      l.retryAt = now+300;
    }
  }
}

void Lamps::tick(Player &player, int64_t now) {
  if (!ready) {
    if (now<probeAt) return;
    ready = socket.begin(56701);
    if (!ready) { ++failures; probeAt = now+3000; return; }
    source = esp_random() | 2U;
    scan(now);
  }
  if (now>=probeAt) {
    IPAddress ip = WiFi.localIP(), mask = WiFi.subnetMask();
    for (int i=0; i<4; ++i) ip[i] |= uint8_t(~mask[i]);
    send(ip,Packet(GetService,source,seq++));
    for (int i=0; i<count; ++i) list[i].account(now);
    if (probes) --probes;
    probeAt = now+(probes ? 800 : 15000);
  }
  uint8_t data[88];
  for (int i=0; i<24 && socket.parsePacket()>0; ++i) {
    int n = socket.read(data,sizeof(data));
    if (socket.available()) socket.clear();
    else receive(socket.remoteIP(),data,n,now);
  }
  int64_t position = player.position(now);
  for (int i=0; i<count; ++i) output(list[i],player,now,position);
}
}  // namespace lifx
