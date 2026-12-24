#include "Panel.h"
#include "Settings.h"
#include "Web.h"
#include <esp_timer.h>
#include <memory>
#include <new>

namespace {
// Leave space in the 16-socket build for four persistent TCP sessions,
// both UDP transports, the HTTP server's own sockets and mDNS.
constexpr int MaxClients = 4;
int64_t nowMs() { return esp_timer_get_time()/1000; }
String param(httpd_req_t *req, const char *key) {
  char query[192], value[64];
  if (httpd_req_get_url_query_str(req,query,sizeof(query))!=ESP_OK ||
      httpd_query_key_value(query,key,value,sizeof(value))!=ESP_OK) return "";
  return value;
}
int valueOf(const String &s) {
  if (!s.length() || s.length()>3) return -1;
  for (size_t i=0; i<s.length(); ++i) if (s[i]<'0' || s[i]>'9') return -1;
  return s.toInt();
}
String quote(const char *s) {
  String out = "\"";
  for (; *s; ++s) {
    if (*s=='"' || *s=='\\') out += '\\';
    out += (unsigned char)*s<32 ? ' ' : *s;
  }
  return out+"\"";
}
esp_err_t errorResponse(httpd_req_t *req, const char *message, const char *status="400 Bad Request") {
  httpd_resp_set_status(req,status);
  httpd_resp_set_type(req,"text/plain; charset=utf-8");
  httpd_resp_sendstr(req,message);
  return ESP_FAIL; // close, especially if a rejected body remains unread
}
bool localHost(httpd_req_t *req) {
  char raw[96];
  if (httpd_req_get_hdr_value_str(req,"Host",raw,sizeof(raw))!=ESP_OK) return false;
  String host(raw);
  host.toLowerCase();
  if (host.endsWith(":80")) host.remove(host.length()-3);
  return host==WiFi.localIP().toString() || host==HOST_NAME || host==String(HOST_NAME)+".local";
}
}  // namespace

void Panel::begin() {
  mutex = xSemaphoreCreateMutex();
  if (!mutex) { Serial.println("Cannot create playback lock."); return; }
  library.begin();
  if (!library.mounted) Serial.println("LittleFS unavailable. Existing data preserved. See README.md.");
  settingsOK = prefs.begin("ledroom",false);
  if (!settingsOK) { Serial.println("Unable to open settings."); return; }
  lamps.load(prefs);
  if (!dots.load(prefs)) Serial.println("Invalid AiDotConfig.h. Regenerate it and rebuild.");
  else Serial.printf("%d AiDot lamp(s) configured.\n",dots.count());
  String last = prefs.isKey("project") ? prefs.getString("project","") : String();
  if (library.exists(last)) {
    std::unique_ptr<char[]> data(new (std::nothrow) char[room::MaxBytes]);
    size_t len;
    if (data && library.read(last,data.get(),len) && !room::parse(player.project,data.get(),len))
      last.toCharArray(player.name,sizeof(player.name));
    else Serial.println("Could not reload saved project.");
  }
  Serial.printf("%d project(s). Playback stopped.\n",library.count);
}

void Panel::online() {
  if (!mutex || server) return;
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 12288;
  cfg.lru_purge_enable = true;
  cfg.recv_wait_timeout = cfg.send_wait_timeout = 3;
  cfg.max_open_sockets = MaxClients;
  if (httpd_start(&server,&cfg)!=ESP_OK) {
    server = nullptr;
    Serial.println("Could not start web server. Retrying.");
    return;
  }
  auto route = [&](const char *url, httpd_method_t method, bool ws=false) {
    httpd_uri_t u = {};
    u.uri = url;
    u.method = method;
    u.user_ctx = this;
    u.handler = [](httpd_req_t *req) {
      return static_cast<Panel *>(req->user_ctx)->handle(req);
    };
    u.is_websocket = ws;
    if (httpd_register_uri_handler(server,&u)!=ESP_OK) Serial.printf("Route failed: %s\n",url);
  };
  route("/",HTTP_GET);
  route("/api/state",HTTP_GET);
  route("/api/project",HTTP_GET);
  route("/api/project",HTTP_POST);
  route("/api/control",HTTP_POST);
  route("/events",HTTP_GET,true);
}

void Panel::offline() {
  if (server) httpd_stop(server);
  server = nullptr;
  lamps.disconnect();
  dots.disconnect();
}

void Panel::tick() {
  if (!mutex) return;
  static uint32_t lastTry = 0;
  if (!server && millis()-lastTry>10000) { lastTry = millis(); online(); }
  Guard guard(mutex);
  const int64_t now = nowMs();
  lamps.tick(player,now);
  dots.tick(player,now,wallClock.unixMs());
}

void Panel::select(const String &name, const room::Project *p) {
  // Caller is the single HTTP writer. Swap only after complete validation.
  {
    Guard guard(mutex);
    name.toCharArray(player.name,sizeof(player.name));
    if (p) player.project = *p;
    player.change(Player::Stopped,nowMs(),true);
  }
  if (settingsOK && !prefs.putString("project",name) && name.length())
    Serial.println("Could not persist selected project.");
}

String Panel::state() {
  String s;
  if (!s.reserve(12288)) return "";
  s = "{\"storage\":";
  s += library.mounted ? "true" : "false";
  s += ",\"projects\":[";
  for (int i=0; i<library.count; ++i) {
    if (i) s+=',';
    s+=quote(library.names[i].c_str());
  }
  s += "],\"name\":";
  Guard guard(mutex);
  int64_t now = nowMs();
  s += quote(player.name);
  s += ",\"mode\":";
  s += quote(player.mode==Player::Playing ? "playing" : player.mode==Player::Paused ? "paused" : "stopped");
  s += ",\"ms\":"+String(player.position(now))+",\"dim\":"+String(player.dim);
  s += ",\"speed4\":"+String(player.speed4)+",\"interval\":"+String(player.interval);
  s += ",\"clockSynced\":";
  s += wallClock.synchronized() ? "true" : "false";
  s += ",\"scanning\":";
  s += lamps.scanning(now) ? "true" : "false";
  s += ",\"failures\":"+String(lamps.failures+dots.failures)+",\"groups\":[";
  const auto &p = player.project;
  if (player.name[0]) for (int i=0; i<p.groupCount; ++i) {
    if (i) s+=',';
    s += quote(p.groups[i].name);
  }
  s += "],\"tracks\":[";
  if (player.name[0]) for (int i=0; i<p.bulbCount; ++i) {
    if (i) s+=',';
    s += String(p.bulbs[i].group);
  }
  s += "],\"lamps\":[";
  for (int i=0; i<lamps.count; ++i) {
    if (i) s+=',';
    const auto &l = lamps.list[i];
    char rgb[8];
    snprintf(rgb,sizeof(rgb),"#%02x%02x%02x",l.preview.r,l.preview.g,l.preview.b);
    s += "{\"brand\":\"LIFX\",\"id\":"+quote(l.serial)+",\"label\":"+quote(l.label);
    s += ",\"track\":"+String(l.binding.track)+",\"online\":";
    s += l.online(now) ? "true" : "false";
    s += ",\"failed\":";
    s += l.powerFailed ? "true" : "false";
    s += ",\"color\":"+quote(l.active ? rgb : "#000000")+"}";
  }
  for (int i=0; i<dots.count(); ++i) {
    if (i || lamps.count) s+=',';
    const auto &l = dots.list[i];
    char rgb[8];
    snprintf(rgb,sizeof(rgb),"#%02x%02x%02x",l.preview.r,l.preview.g,l.preview.b);
    s += "{\"brand\":\"AiDot\",\"id\":\"aidot-"+String(dots.id(i))+"\",\"label\":"+quote(dots.label(i));
    s += ",\"track\":"+String(l.track)+",\"online\":";
    s += l.phase==aidot::Lamp::Online ? "true" : "false";
    s += ",\"failed\":";
    s += l.failed ? "true" : "false";
    s += ",\"authError\":";
    s += l.authError ? "true" : "false";
    s += ",\"color\":"+quote(l.active ? rgb : "#000000")+"}";
  }
  s += "]}";
  return s;
}

// Keep WS notifications small. The same state endpoint also handles initial
// page load, reconnects and browsers that only poll.
void Panel::notify() {
  int clients[MaxClients];
  size_t count = MaxClients;
  if (httpd_get_client_list(server,&count,clients)!=ESP_OK) return;
  uint8_t data[] = "change";
  httpd_ws_frame_t f = {};
  f.type = HTTPD_WS_TYPE_TEXT;
  f.payload = data;
  f.len = sizeof(data)-1;
  for (size_t i=0; i<count; ++i)
    if (httpd_ws_get_fd_info(server,clients[i])==HTTPD_WS_CLIENT_WEBSOCKET)
      httpd_ws_send_frame_async(server,clients[i],&f);
}

const char *Panel::control(httpd_req_t *req) {
  const String action = param(req,"action");
  const String name = param(req,"name");
  const String rawValue = param(req,"value");
  int value = valueOf(rawValue);
  if (action=="select" || action=="delete") {
    if (!library.exists(name)) return "Unknown project.";
    if (player.mode!=Player::Stopped) return "Stop playback first.";
    if (action=="delete") {
      if (!library.erase(name)) return "Delete failed.";
      if (name==player.name) select("",nullptr);
    } else {
      std::unique_ptr<char[]> data(new (std::nothrow) char[room::MaxBytes]);
      std::unique_ptr<room::Project> next(new (std::nothrow) room::Project);
      size_t len;
      if (!data || !next) return "Insufficient memory to load project.";
      if (!library.read(name,data.get(),len)) return "Project read failed.";
      if (auto why = room::parse(*next,data.get(),len)) return why;
      select(name,next.get());
    }
    return nullptr;
  }
  Guard guard(mutex);
  const int64_t now = nowMs();
  if (action=="clock") {
    if (!wallClock.sync(rawValue.c_str())) return "Cannot set clock. Send Unix milliseconds for 2020 through 2099.";
    dots.retryAfterSync(now);
  } else if (action=="scan") {
    if (!lamps.scanning(now)) { lamps.scan(now); dots.scan(now); }
  } else if (action=="map") {
    if (player.mode!=Player::Stopped) return "Stop playback before mapping.";
    const String id = param(req,"id");
    if (value<0 || value>(player.name[0] ? player.project.bulbCount : 0))
      return "Choose a valid virtual bulb number.";
    if (!settingsOK) return "Settings unavailable.";
    if (id.startsWith("aidot-")) {
      if (!dots.bind(prefs,id.c_str()+6,value)) return "Cannot save AiDot mapping.";
    } else {
      auto *lamp = lamps.find(id.c_str());
      if (!lamp || !lamps.bind(prefs,*lamp,value)) return "Cannot save LIFX mapping.";
    }
  } else if (action=="play" || action=="restart") {
    if (!player.name[0]) return "Select a project first.";
    if (!lamps.mapped(player,now) && !dots.mapped(player)) return "Assign a virtual bulb to an online lamp first.";
    player.change(Player::Playing,now,action=="restart");
  } else if (action=="pause" && player.mode==Player::Playing) {
    player.change(Player::Paused,now);
  } else if (action=="stop") {
    player.change(Player::Stopped,now);
  } else if (action=="dim" && value>=0 && value<=100) {
    player.dim = value;
    ++player.revision;
  } else if (action=="speed" && value>=1 && value<=40) {
    player.speed(value,now);
  } else if (action=="interval" && Player::validInterval(value)) {
    player.interval = value;
    ++player.revision;
  } else return "Invalid command or value.";
  return nullptr;
}

esp_err_t Panel::project(httpd_req_t *req) {
  const String name = param(req,"name");
  if (!Library::valid(name)) return errorResponse(req,"Use 1–40 letters, digits, dashes or underscores.");
  if (!library.mounted) return errorResponse(req,"LittleFS is unavailable.");
  bool upload = req->method==HTTP_POST;
  size_t n = req->content_len;
  if (upload) {
    if (!n || n>room::MaxBytes) return errorResponse(req,"Project must be 1–32768 bytes.","413 Content Too Large");
    if (library.exists(name) && param(req,"replace")!="1")
      return errorResponse(req,"Project already exists.","409 Conflict");
    if (player.mode!=Player::Stopped && name==player.name)
      return errorResponse(req,"Stop playback before replacing the active project.");
  }
  std::unique_ptr<char[]> data(new (std::nothrow) char[upload ? n : room::MaxBytes]);
  if (!data) return errorResponse(req,"Insufficient memory for project.");
  if (!upload) {
    if (!library.read(name,data.get(),n)) return errorResponse(req,"File unavailable.","404 Not Found");
    httpd_resp_set_type(req,"application/json");
    String header = "attachment; filename=\""+name+".json\"";
    httpd_resp_set_hdr(req,"Content-Disposition",header.c_str());
    return httpd_resp_send(req,data.get(),n);
  }
  size_t received = 0;
  const int64_t deadline = nowMs()+10000;
  while (received<n) {
    int got = httpd_req_recv(req,data.get()+received,n-received);
    if (got<=0 || nowMs()>deadline) return errorResponse(req,"Incomplete upload.","408 Request Timeout");
    received += got;
  }
  std::unique_ptr<room::Project> next(new (std::nothrow) room::Project);
  if (!next) return errorResponse(req,"Insufficient memory to validate.");
  if (auto why = room::parse(*next,data.get(),n)) return errorResponse(req,why);
  if (!library.save(name,data.get(),n)) return errorResponse(req,"Save failed. Check space and the 32-project limit.");
  if (player.mode==Player::Stopped) select(name,next.get());
  notify();
  return httpd_resp_sendstr(req,"OK");
}

esp_err_t Panel::handle(httpd_req_t *req) {
  if (req->method!=HTTP_GET && req->method!=HTTP_POST) return ESP_FAIL;
  if (!localHost(req)) return errorResponse(req,"Use the device IP or local hostname.","403 Forbidden");
  httpd_resp_set_hdr(req,"Cache-Control","no-store");
  httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
  httpd_resp_set_hdr(req,"X-Frame-Options","DENY");
  if (req->method==HTTP_POST) {
    // Prevent cross-origin form submissions. No CORS preflights are allowed.
    char marker[4];
    if (httpd_req_get_hdr_value_str(req,"X-LED-Room",marker,sizeof(marker))!=ESP_OK || strcmp(marker,"1"))
      return errorResponse(req,"Missing X-LED-Room header.","403 Forbidden");
  }
  String path(req->uri);
  int q = path.indexOf('?');
  if (q>=0) path.remove(q);
  if (path=="/events") return ESP_OK;
  if (path=="/") {
    httpd_resp_set_type(req,"text/html; charset=utf-8");
    return httpd_resp_send(req,INDEX_HTML,sizeof(INDEX_HTML)-1);
  }
  if (path=="/api/project") return project(req);
  if (path=="/api/state") {
    String body = state();
    if (!body.length()) return errorResponse(req,"Out of memory.","503 Service Unavailable");
    httpd_resp_set_type(req,"application/json");
    return httpd_resp_send(req,body.c_str(),body.length());
  }
  if (req->content_len) return errorResponse(req,"Use query parameters.");
  if (auto why = control(req)) return errorResponse(req,why);
  notify();
  return httpd_resp_sendstr(req,"OK");
}
