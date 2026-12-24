#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_http_server.h>
#include "Library.h"
#include "Lamps.h"
#include "AiDot.h"
#include "ControllerClock.h"

// HTTP receives, filesystem activity and HTML responses occur on
// httpd's task. Only shared playback state needs the short critical sections.
class Panel {
  Preferences prefs;
  Library library;
  httpd_handle_t server = nullptr;
  SemaphoreHandle_t mutex = nullptr;
  Player player;
  ControllerClock wallClock;
  lifx::Lamps lamps;
  aidot::Lamps dots;
  bool settingsOK = false;
  struct Guard {
    SemaphoreHandle_t lock;
    Guard(SemaphoreHandle_t m) : lock(m) { xSemaphoreTake(lock,portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(lock); }
  };
  void select(const String &name, const room::Project *p);
  void notify();
  String state();
  const char *control(httpd_req_t *req);
  esp_err_t project(httpd_req_t *req);
  esp_err_t handle(httpd_req_t *req);
public:
  void begin();
  void online();
  void offline();
  void tick();
};
