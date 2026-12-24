// Wire format and device variants from AiDot's local client:
// https://github.com/AiDot-Development-Team/python-AiDot/tree/main/aidot
#include "AiDotProtocol.h"
#include <aes/esp_aes.h>
#include <cJSON.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

namespace aidot {
namespace {
// Public discovery protocol constant. Individual sessions use the owner's
// device keys, never this broadcast key.
const uint8_t DiscoveryKey[32] = "T54uednca587";
using Json = std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
Json parseJson(const char *text) {
  // Bound cJSON recursion on the small Arduino loop stack.
  int depth = 0;
  bool quoted = false;
  for (const char *p=text; *p; ++p) {
    if (quoted && *p=='\\' && p[1]) { ++p; continue; }
    if (*p=='"') quoted=!quoted;
    if (quoted) continue;
    if ((*p=='{' || *p=='[') && ++depth>12) return {nullptr,cJSON_Delete};
    if (*p=='}' || *p==']') --depth;
  }
  return {cJSON_ParseWithOpts(text,nullptr,true),cJSON_Delete};
}
const cJSON *field(const cJSON *obj, const char *name) {
  return cJSON_GetObjectItemCaseSensitive(obj,name);
}
const char *str(const cJSON *obj, const char *name) {
  return cJSON_GetStringValue(field(obj,name));
}
template<size_t N>
bool copyField(char (&dest)[N], const char *src, bool identifier=false) {
  if (!src || !*src || strlen(src)>=N) return false;
  if (identifier && strspn(src,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")!=strlen(src))
    return false;
  strcpy(dest,src);
  return true;
}

// The vendor protocol requires AES-ECB with PKCS#7 padding. Use the ESP32
// hardware library for the whole block operation.
bool transform(uint8_t *buf, int size, const Device *device, int mode) {
  esp_aes_context ctx;
  esp_aes_init(&ctx);
  int err = esp_aes_setkey(&ctx,device ? device->key : DiscoveryKey,
                            device ? device->keyBytes*8 : 256);
  for (int i=0; !err && i<size; i+=16) {
    uint8_t block[16];
    err = esp_aes_crypt_ecb(&ctx,mode,buf+i,block);
    if (!err) memcpy(buf+i,block,16);
  }
  esp_aes_free(&ctx);
  return !err;
}
Json decode(uint8_t *buf, int n, const Device *d) {
  if (n<=0 || n>MaxReply || n%16 || !transform(buf,n,d,ESP_AES_DECRYPT))
    return {nullptr,cJSON_Delete};
  int pad = buf[n-1];
  if (!pad || pad>16) return {nullptr,cJSON_Delete};
  for (int i=n-pad; i<n; ++i) if (buf[i]!=pad) return {nullptr,cJSON_Delete};
  if (memchr(buf,0,n-pad)) return {nullptr,cJSON_Delete};
  buf[n-pad] = 0;
  return parseJson(reinterpret_cast<char *>(buf));
}
}  // namespace

bool Config::parse(const char *json) {
  auto root = parseJson(json);
  const auto *list = field(root.get(),"devices");
  if (!cJSON_IsArray(list)) return false;
  count = cJSON_GetArraySize(list);
  if (!count || count>MaxDevices || !copyField(user,str(root.get(),"user"),true)) return false;
  for (int i=0; i<count; ++i) {
    const auto *obj = cJSON_GetArrayItem(list,i);
    Device &d = devices[i];
    const auto *pw = field(obj,"password");
    const char *key = str(obj,"key");
    if (!copyField(d.id,str(obj,"id"),true) || !copyField(d.label,str(obj,"label")) ||
        !key || !*key || strlen(key)>sizeof(d.key) ||
        (!cJSON_IsString(pw) && !cJSON_IsNull(pw)) ||
        !cJSON_PrintPreallocated(const_cast<cJSON *>(pw),d.password,sizeof(d.password),false))
      return false;
    for (int j=0; j<i; ++j) if (!strcmp(devices[j].id,d.id)) return false;
    d.keyBytes = std::max(16,int(strlen(key)));
    if (d.keyBytes!=16 && d.keyBytes!=24 && d.keyBytes!=32) return false;
    memcpy(d.key,key,strlen(key));
    d.extended = cJSON_IsTrue(field(obj,"extended"));
    d.legacy = cJSON_IsTrue(field(obj,"legacy"));
    copyField(d.ip,str(obj,"ip"));
  }
  return true;
}

int discoveryIndex(uint8_t *body, int size, const Config &config) {
  auto root = decode(body,size,nullptr);
  const char *id = str(field(root.get(),"payload"),"devId");
  if (id) for (int i=0; i<config.count; ++i)
    if (!strcmp(config.devices[i].id,id)) return i;
  return -1;
}

bool Reply::read(uint8_t *body, int size, const Device &device) {
  auto root = decode(body,size,&device);
  if (!root) return false;
  auto *status = field(field(root.get(),"ack"),"code");
  if (cJSON_IsNumber(status)) code = status->valueint;
  auto *number = field(field(root.get(),"payload"),"ascNumber");
  if (cJSON_IsNumber(number) && number->valuedouble>0 && number->valuedouble<UINT32_MAX)
    asc = uint32_t(number->valuedouble);
  return true;
}

int Packet::build(const Device *device, int type, const char *format, ...) {
  const int header = device ? 8 : 0;
  uint8_t *data = bytes+header;
  va_list args;
  va_start(args,format);
  int n = vsnprintf(reinterpret_cast<char *>(data),1024,format,args);
  va_end(args);
  if (n<=0 || n>=1024) return 0;
  int pad = 16-n%16;
  memset(data+n,pad,pad);
  n+=pad;
  if (!transform(data,n,device,ESP_AES_ENCRYPT)) return 0;
  if (device) {
    bytes[0]=0x1e; bytes[1]=0xed; bytes[2]=0; bytes[3]=type;
    bytes[4]=bytes[5]=0; bytes[6]=n>>8; bytes[7]=n;
  }
  return header+n;
}

int Packet::discover(const char *user, int64_t ms) {
  return build(nullptr,0,
    R"({"protocolVer":"2.0.0","service":"device","method":"devDiscoveryReq","seq":"%09u","srcAddr":"0.%s","tst":%lld,"payload":{"extends":{},"localCtrFlag":1,"timestamp":"%lld"}})",
    unsigned((ms+1)%1000000000),user,(long long)ms,(long long)ms);
}
int Packet::login(const char *user, const Device &d, int64_t ms) {
  time_t seconds = ms/1000;
  struct tm utc;
  gmtime_r(&seconds,&utc);
  char time[24];
  strftime(time,sizeof(time),"%Y-%m-%d %H:%M:%S",&utc);
  return build(&d,1,
    R"({"service":"device","method":"loginReq","seq":"%09u","srcAddr":"%s","deviceId":"%s","payload":{"userId":"%s","password":%s,"timestamp":"%s.%03u000","ascNumber":1}})",
    unsigned(ms%1000000000),user,d.id,user,d.password,time,unsigned(ms%1000));
}
int Packet::ping(const Device &d) {
  return build(&d,2,
    R"({"service":"test","method":"pingreq","seq":"123456","srcAddr":"123456","payload":{}})");
}
int Packet::action(const char *user, const Device &d, int64_t ms, uint32_t seq,
                   uint32_t asc, const char *attr, bool query) {
  // Older devices expect the session to identify the sender and empty
  // credential fields after login. Newer devices expect all fields.
  return build(&d,1,
    R"({"method":"%s","service":"device","clientId":"%s%s","srcAddr":"0.%s","seq":"ha93%05u","payload":{"devId":"%s","parentId":"%s","userId":"%s","password":%s,"attr":%s,"channel":"tcp","ascNumber":%u},"tst":%lld,"deviceId":"%s"})",
    query ? "getDevAttrReq" : "setDevAttrReq",d.extended ? "ha-" : "",d.extended ? user : "",
    user,unsigned(seq),d.extended ? d.id : "",d.extended ? d.id : "",d.extended ? user : "",
    d.extended ? d.password : "\"\"",attr,unsigned(asc),(long long)ms,d.id);
}
int Packet::color(const char *user, const Device &d, int64_t ms, uint32_t seq,
                  uint32_t asc, room::RGB rgb) {
  // One attribute update per sample. Keep the chromaticity at full scale
  // and apply the intensity via Dimming. RGBW=0 means red on some firmware.
  int peak = std::max({rgb.r,rgb.g,rgb.b});
  if (!peak) return action(user,d,ms,seq,asc,R"({"OnOff":0})");
  auto channel = [peak](int value) { return uint32_t((value*255+peak/2)/peak); };
  uint32_t packed = channel(rgb.r)<<24 | channel(rgb.g)<<16 | channel(rgb.b)<<8;
  char attr[80];
  snprintf(attr,sizeof(attr),R"({"OnOff":1,"Dimming":%d,"RGBW":%ld})",
           std::max(1,(peak*100+127)/255),long(int32_t(packed)));
  return action(user,d,ms,seq,asc,attr);
}
}  // namespace aidot
