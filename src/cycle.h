#pragma once
#include <ArduinoJson.h>

template <class Input> bool accepted(Input &body) {
  StaticJsonDocument<2048> doc;
  if (deserializeJson(doc, body) || !doc.is<JsonObject>())
    return false;
  JsonVariant err = doc["err"];
  return err.isNull() || (err.is<JsonArray>() && !err.size()) ||
         (err.is<const char *>() && !*err.as<const char *>());
}

struct Cycles {
  unsigned failures = 0;
  bool record(bool measured, bool delivered, unsigned limit) {
    failures = measured && delivered ? 0 : failures + 1;
    return failures >= limit;
  }
};
