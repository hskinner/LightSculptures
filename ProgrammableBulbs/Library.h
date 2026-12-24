#pragma once
#include <LittleFS.h>
#include "Room.h"

// Used only at startup and by the single HTTP server task.
class Library {
public:
  static constexpr int Limit = 32;
  String names[Limit];
  int count = 0;
  bool mounted = false;
  void begin();
  bool exists(const String &name) const;
  bool read(const String &name, char *dst, size_t &len);
  bool save(const String &name, const char *data, size_t len);
  bool erase(const String &name);
  static bool valid(const String &name);
private:
  void refresh();
  static String path(const String &name) { return "/rooms/" + name + ".json"; }
};
