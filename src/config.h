#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#if CONFIG_IDF_TARGET_ESP32C3
constexpr int led = 8, active = LOW;
const char *defaultPin = "4", *board = "esp32c3";
const int pins[] = {0, 1, 2, 3, 4, 5, 6, 7, 10};
#else
constexpr int led = 2, active = HIGH;
const char *defaultPin = "15", *board = "esp32";
const int pins[] = {4,  5,  12, 13, 14, 15, 16, 17, 18,
                    19, 21, 22, 23, 25, 26, 27, 32, 33};
#endif

const char *keys[] = {"WIFI_SSID",   "WIFI_PASS",  "SUBMIT_URL", "SUBMIT_USER",
                      "SUBMIT_PASS", "HWID",       "INTERVAL",   "MAX_FAILURES",
                      "TEMP_PIN",    "LED_ENABLED"};
enum Field {
  SSID,
  PASS,
  URL,
  USER,
  AUTH,
  ID,
  PERIOD,
  LIMIT,
  PIN,
  LED_ON_CFG,
  COUNT
};
Preferences prefs;
struct Config {
  String v[COUNT] = {
      "",         "", "http://in.meteo38.ru/meteo/_in", "", "", "", "300", "5",
      defaultPin, "1"};
  int num(int i) const { return v[i].toInt(); }
  bool valid(int i) const {
    const auto &s = v[i];
    for (unsigned j = 0; j < s.length(); j++)
      if ((unsigned char)s[j] < 32 || s[j] == 127)
        return false;
    if (s.length() > 240 || s.indexOf('\r') >= 0 || s.indexOf('\n') >= 0)
      return false;
    switch (i) {
    case SSID:
      return s.length() && s.length() <= 32;
    case PASS:
      return s.length() <= 63;
    case URL: {
      int start = s.startsWith("http://")    ? 7
                  : s.startsWith("https://") ? 8
                                             : 0;
      return start && s.length() > start && s[start] != '/' &&
             s[start] != ':' && s.indexOf(' ') < 0 && s.indexOf('@') < 0 &&
             s.indexOf('#') < 0 && s.indexOf('?') < 0;
    }
    case USER:
      return s.indexOf(':') < 0;
    case AUTH:
      return true;
    case ID:
      return s.length() <= 64;
    }
    if (s.length() > 5 || String(num(i)) != s)
      return false;
    if (i == PIN) {
      for (int p : pins)
        if (p == num(i))
          return true;
      return false;
    }
    if (i == LED_ON_CFG)
      return s == "0" || s == "1";
    return num(i) > 0 && num(i) <= (i == PERIOD ? 86400 : 255);
  }
  bool valid() const {
    for (int i = 0; i < COUNT; i++)
      if (!valid(i))
        return false;
    return v[USER].length() || !v[AUTH].length();
  }
  bool save() const {
    StaticJsonDocument<2048> doc;
    for (int i = 0; i < COUNT; i++)
      doc[keys[i]] = v[i];
    String data;
    if (doc.overflowed() || !serializeJson(doc, data))
      return false;
    return prefs.putString("config", data) > 0;
  }
  bool load() {
    StaticJsonDocument<2048> doc;
    if (deserializeJson(doc, prefs.getString("config", "")))
      return false;
    for (int i = 0; i < COUNT; i++) {
      if (!doc[keys[i]].is<const char *>())
        return false;
      v[i] = doc[keys[i]].as<String>();
    }
    return valid();
  }
} cfg, pending;
