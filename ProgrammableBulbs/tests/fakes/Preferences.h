#pragma once
#include <map>
#include <string>
#include <vector>
struct Preferences {
  std::map<std::string,std::vector<uint8_t>> data;
  bool isKey(const char *key) { return data.count(key); }
  bool remove(const char *key) { return data.erase(key); }
  size_t getBytesLength(const char *key) { return data.at(key).size(); }
  size_t getBytes(const char *key,void *dst,size_t n) {
    auto &bytes=data.at(key);
    if (n<bytes.size()) return 0;
    memcpy(dst,bytes.data(),bytes.size());
    return bytes.size();
  }
  size_t putBytes(const char *key,const void *src,size_t n) {
    auto p=static_cast<const uint8_t *>(src);
    data[key].assign(p,p+n);
    return n;
  }
};
