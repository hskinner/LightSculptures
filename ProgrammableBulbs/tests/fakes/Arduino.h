#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
struct Console {
  void printf(const char *,...) {}
};
inline Console Serial;
