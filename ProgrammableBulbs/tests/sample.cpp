// Desktop adapter used only by compare.py.
#include "../Room.h"
#include <cassert>
#include <iostream>
#include <iterator>
#include <string>

int main() {
  using namespace room;
  HSBK red = convert({255,0,0},4000), grey = convert({32,32,32},4000);
  assert(!red.hue && red.brightness==65535 && red.saturation==65535);
  assert(!grey.saturation && grey.brightness==8224 && grey.kelvin==4000);
  assert(convert({0,0,255},3500).hue==43691 && !convert({0,0,0},4000).brightness);
  static Project project;
  std::string json;
  while (std::getline(std::cin,json)) {
    if (const char *error = parse(project,json.data(),json.size())) {
      std::cout << "ERROR " << error << '\n';
      continue;
    }
    for (int i=0; i<project.bulbCount; ++i) std::cout << project.bulbs[i].start << " ";
    std::cout << '\n';
    std::string line;
    while (std::getline(std::cin,line) && line!="end") {
      int64_t t = std::stoll(line);
      for (int i=0; i<project.bulbCount; ++i) {
        auto s = sample(project,i,t);
        assert(s.edgeMs>0);
        auto f = frame(project,i,t,100,4,100);
        assert(f.nextMs>=50 && f.nextMs<150);
        if (s.instant) assert(!f.fadeMs);
        std::cout << int(s.color.r) << ' ' << int(s.color.g) << ' ' << int(s.color.b) << ' ';
      }
      std::cout << '\n';
    }
  }
}
