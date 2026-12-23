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

// Keep a bounded, single-line preview while the JSON parser reads the full
// reply.
template <class Next> struct ResponseReader {
  Next next;
  explicit ResponseReader(Next source) : next(source) {}
  static constexpr size_t limit = 1024;
  char preview[limit + 1] = {};
  size_t used = 0;
  bool truncated = false;
  bool ended = false;

  int read() {
    if (ended)
      return -1;
    int c = next();
    if (c < 0)
      ended = true;
    else if (used < limit)
      preview[used++] = c < 32 || c == 127 ? ' ' : char(c);
    else if (!truncated) {
      truncated = true;
      if ((c & 0xc0) == 0x80) {
        while (used && (preview[used - 1] & 0xc0) == 0x80)
          --used;
        if (used)
          --used;
        preview[used] = 0;
      }
    }
    return c;
  }

  void finish() {
    while (!truncated && read() >= 0) {
    }
  }
};
