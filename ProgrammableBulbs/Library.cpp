#include "Library.h"
#include <esp_partition.h>
#include <algorithm>

// Never format an unrecognized or damaged filesystem automatically.
static bool blankPartition() {
  auto *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,"spiffs");
  if (!part) return false;
  uint8_t data[512];
  for (size_t offset=0; offset<part->size; offset+=sizeof(data)) {
    if (esp_partition_read(part,offset,data,sizeof(data))!=ESP_OK) return false;
    for (auto c : data) if (c!=0xff) return false;
  }
  return true;
}

void Library::begin() {
  if (!LittleFS.begin(false) && !(blankPartition() && LittleFS.begin(true))) return;
  if (!LittleFS.exists("/rooms") && !LittleFS.mkdir("/rooms")) return;
  mounted = true;
  refresh();
}

bool Library::valid(const String &name) {
  if (!name.length() || name.length()>40) return false;
  for (size_t i=0; i<name.length(); ++i) {
    char c = name[i];
    if (!(c>='A' && c<='Z') && !(c>='a' && c<='z') && !(c>='0' && c<='9') &&
        c!='-' && c!='_') return false;
  }
  return true;
}

void Library::refresh() {
  count = 0;
  File dir = LittleFS.open("/rooms");
  while (dir && count<Limit) {
    File f = dir.openNextFile();
    if (!f) break;
    String name = f.name();
    if (f.isDirectory() || !name.endsWith(".json")) continue;
    name.remove(name.length()-5);
    if (valid(name)) names[count++] = name;
  }
  std::sort(names,names+count);
}

bool Library::exists(const String &name) const {
  for (int i=0; i<count; ++i) if (name==names[i]) return true;
  return false;
}

bool Library::read(const String &name, char *dst, size_t &len) {
  if (!exists(name)) return false;
  File f = LittleFS.open(path(name));
  if (!f) return false;
  len = f.size();
  return len && len<=room::MaxBytes && f.read((uint8_t *)dst,len)==len;
}

bool Library::save(const String &name, const char *data, size_t len) {
  if (!mounted || !valid(name) || (count>=Limit && !exists(name))) return false;
  const char *tmp = "/rooms/.upload";
  File f = LittleFS.open(tmp,FILE_WRITE);
  if (!f) return false;
  bool ok = f.write((const uint8_t *)data,len)==len;
  f.close();
  // Reopen before the atomic LittleFS rename to catch a failed flush.
  f = LittleFS.open(tmp);
  ok = ok && f && f.size()==len;
  char block[256];
  for (size_t pos=0; ok && pos<len; pos+=sizeof(block)) {
    size_t n = std::min(sizeof(block),len-pos);
    ok = f.read((uint8_t *)block,n)==n && memcmp(block,data+pos,n)==0;
  }
  f.close();
  if (!ok || !LittleFS.rename(tmp,path(name))) {
    LittleFS.remove(tmp);
    return false;
  }
  refresh();
  return exists(name);
}

bool Library::erase(const String &name) {
  if (!exists(name) || !LittleFS.remove(path(name))) return false;
  refresh();
  return true;
}
