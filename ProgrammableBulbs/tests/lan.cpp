// Exercise the actual Arduino LAN loop against an in-memory UDP socket.
#include "../Lamps.h"
#include <cassert>
#include <iostream>
using namespace lifx;
using Bytes = WiFiUDP::Bytes;
auto &sent = WiFiUDP::sent;
auto &received = WiFiUDP::received;
const uint8_t id[6] = {0xd0,0x73,0xd5,0x01,0x02,0x03};

Bytes reply(const Bytes &q, int type, int len) {
  Bytes p(q.begin(),q.begin()+36);
  p.resize(len);
  put16(p.data(),len);
  put16(p.data()+32,type);
  memcpy(p.data()+8,id,6);
  return p;
}
int type(const Bytes &b) { return read16(b.data()+32); }

int main() {
  Lamps net;
  Preferences prefs;
  Player player;
  const char json[] = R"({"groups":[{"colors":["#ff0000","#00ff00"],"curve":"Linear","transition_ms":1000}],"bulbs":[{}]})";
  assert(!room::parse(player.project,json,sizeof(json)-1));
  net.tick(player,0);
  assert(sent.size()==1 && type(sent.front())==GetService);
  assert(read16(sent[0].data()+2)==0x3400);
  Bytes service=reply(sent[0],StateService,41);
  service[36]=1;
  put32(service.data()+37,56700);
  received.push_back(service);
  net.tick(player,1);
  assert(sent.size()==2 && type(sent[1])==GetColor);
  Bytes state=reply(sent[1],LightState,88);
  memcpy(state.data()+48,"Desk",4);
  Bytes invalid=state;
  invalid[6]^=8;
  received.push_back(invalid);
  net.tick(player,2);
  assert(!net.count);
  received.push_back(state);
  received.push_back(state);
  net.tick(player,3);
  assert(net.count==1 && sent.size()==2 && !net.mapped(player,3));
  Lamp *lamp=net.find("d073d5010203");
  assert(lamp && !strcmp(lamp->label,"Desk"));
  assert(net.bind(prefs,*lamp,1) && net.mapped(player,3));
  player.change(Player::Playing,4);
  net.tick(player,4);
  assert(sent.size()==4);
  auto &paint=sent[2];
  assert(type(paint)==SetColor && paint.size()==49 && paint[22]==0);
  assert(read16(paint.data()+2)==0x1400 && !memcmp(paint.data()+8,id,6));
  assert(!read16(paint.data()+37) && read16(paint.data()+39)==65535);
  assert(read16(paint.data()+41)==65535 && read16(paint.data()+43)==4000);
  assert(type(sent[3])==SetPower && sent[3][22]==2 && read16(sent[3].data()+36)==65535);
  auto ack=reply(sent.back(),Ack,36);
  net.tick(player,54);
  assert(sent.size()==4); // no early second frame
  net.tick(player,104);
  assert(type(sent.back())==SetColor && read32(sent.back().data()+45)==100);
  net.tick(player,304);
  assert(type(sent.back())==SetPower && lamp->attempts==2);
  received.push_back(ack); // late reply to the first send
  net.tick(player,305);
  assert(lamp->pending);
  received.push_back(reply(sent.back(),Ack,36));
  net.tick(player,306);
  assert(!lamp->pending);
  player.speed(8,404);
  assert(player.position(504)==600);
  player.change(Player::Paused,504);
  net.tick(player,504);
  assert(player.position(5504)==600 && read32(sent.back().data()+45)==0);
  player.change(Player::Playing,554);
  assert(player.position(654)==800);
  player.change(Player::Stopped,654);
  net.tick(player,654);
  assert(type(sent.back())==SetPower && read16(sent.back().data()+36)==0);
  net.tick(player,954);
  net.tick(player,1254);
  net.tick(player,1554);
  assert(net.failures==1 && lamp->powerFailed);
  Lamps reboot;
  reboot.load(prefs);
  assert(reboot.count==1 && reboot.list[0].binding.track==1);
  assert(!reboot.mapped(player,2000));
  reboot.tick(player,2000);
  WiFiUDP::sender=9;
  received.push_back(state);
  reboot.tick(player,2002);
  assert(reboot.mapped(player,2002) && reboot.list[0].ip.back()==9);
  assert(!reboot.mapped(player,38000));
  // Count color writes at each UI setting, in a quiet interval between scans.
  player.change(Player::Playing,2100);
  reboot.tick(player,2100);
  received.push_back(reply(sent.back(),Ack,36));
  int now=2101;
  while (now<4000) reboot.tick(player,now++);
  for (int interval : {500,200,100,67,50}) {
    player.interval=interval;
    ++player.revision;
    // Let the immediate control update settle before measuring steady state.
    for (int ms=0; ms<1050; ++ms) reboot.tick(player,now++);
    sent.clear();
    for (int ms=0; ms<1000; ++ms) reboot.tick(player,now++);
    assert(int(sent.size())==1000/interval || int(sent.size())==(999/interval)+1);
    for (const auto &packet : sent) assert(type(packet)==SetColor);
  }
  reboot.disconnect();
  assert(!reboot.mapped(player,now));
  std::cout << "Discovery, binding, LAN frames, clock, retries, reconnect and 2/5/10/15/20 Hz passed\n";
}
