#pragma once
#include <ArduinoJson.h>
#include <cstring>

inline bool jsonSpace(int c) {
  return c == ' ' || c == '\r' || c == '\n' || c == '\t';
}

// ArduinoJson accepts single quotes, bare keys and relaxed numeric syntax.
// Check tokens as they arrive, leaving structure and decoding to ArduinoJson.
template <class Next> struct ResponseReader {
  Next next;
  explicit ResponseReader(Next source) : next(source) {}
  bool quoted = false, escaped = false, valid = true, empty = true;
  int previous = 0;
  enum Number {
    None,
    Sign,
    Zero,
    Integer,
    Point,
    Fraction,
    Exp,
    ExpSign,
    Power
  };
  Number number = None;

  void checkNumber(int c) {
    if (c >= '0' && c <= '9') {
      switch (number) {
      case None:
      case Sign:
        number = c == '0' ? Zero : Integer;
        break;
      case Zero:
        valid = false;
        break;
      case Point:
        number = Fraction;
        break;
      case Exp:
      case ExpSign:
        number = Power;
        break;
      default:
        break;
      }
    } else if (c == '-' && number == None)
      number = Sign;
    else if ((c == '+' || c == '-') && number == Exp)
      number = ExpSign;
    else if (c == '.' && (number == Integer || number == Zero))
      number = Point;
    else if ((c == 'e' || c == 'E') &&
             (number == Integer || number == Zero || number == Fraction))
      number = Exp;
    else {
      if (number == Sign || number == Point || number == Exp ||
          number == ExpSign || c == '+' || c == '-' || c == '.')
        valid = false;
      number = None;
    }
  }

  int read() {
    int c = next();
    if (c < 0)
      return -1;
    empty = false;
    if (quoted) {
      if (c < 32)
        valid = false;
      if (escaped)
        escaped = false;
      else if (c == '\\')
        escaped = true;
      else if (c == '"')
        quoted = false;
    } else {
      checkNumber(c);
      if (jsonSpace(c))
        return c;
      if (c == '\'' || c < 32 || (c == ':' && previous != '"'))
        valid = false;
      quoted = c == '"';
    }
    previous = c;
    return c;
  }
};

struct Response {
  bool parsed = false;
  static constexpr size_t limit = 1024;
  char text[limit + 1] = {};
  bool truncated = false;
  bool accepted = false;
};

inline bool safeValue(JsonVariantConst value, const char *wifi,
                      const char *auth) {
  if (value.isNull())
    return true;
  char number[48];
  const char *text;
  if (value.is<const char *>()) {
    JsonString s = value.as<JsonString>();
    text = s.c_str();
    if (strlen(text) != s.size())
      return false;
  } else if (value.is<double>()) {
    serializeJson(value, number, sizeof(number));
    text = number;
  } else
    return false;
  return !(*wifi && strstr(text, wifi)) && !(*auth && strstr(text, auth));
}

inline bool safeField(JsonPair field, const char *wifi, const char *auth) {
  auto key = field.key();
  if (key.size() != strlen(key.c_str()))
    return false;
  auto value = field.value();
  if (key == "ok" || key == "err") {
    if (value.is<JsonArray>()) {
      for (auto item : value.as<JsonArray>())
        if (!safeValue(item, wifi, auth))
          return false;
      return true;
    }
  } else if (key != "msg" && key != "st" && key != "ts" && key != "hwid")
    return false;
  return safeValue(value, wifi, auth);
}

template <class Next>
Response parseResponse(Next next, const char *wifi, const char *auth) {
  Response result;
  ResponseReader<Next> reader(next);
  StaticJsonDocument<2048> doc;
  auto error = deserializeJson(doc, reader);
  if (error || !reader.valid || !doc.is<JsonObject>()) {
    strcpy(result.text, reader.empty ? "(empty)" : "(invalid response)");
    return result;
  }
  // The parser stops at the closing brace. Only JSON whitespace may follow.
  for (int c; (c = reader.next()) >= 0;)
    if (!jsonSpace(c)) {
      strcpy(result.text, "(invalid response)");
      return result;
    }
  result.parsed = true;
  JsonVariant err = doc["err"];
  result.accepted = err.isNull() || (err.is<JsonArray>() && !err.size()) ||
                    (err.is<const char *>() && !err.as<JsonString>().size());
  auto object = doc.as<JsonObject>();
  for (auto it = object.begin(); it != object.end();) {
    auto field = it;
    ++it;
    if (!safeField(*field, wifi, auth))
      object.remove(field);
  }
  if (serializeJson(object, result.text, sizeof(result.text)) >
      Response::limit) {
    size_t end = Response::limit;
    while (end && (result.text[end] & 0xc0) == 0x80)
      --end;
    result.text[end] = 0;
    result.truncated = true;
  }
  for (char &c : result.text)
    if ((c && (unsigned char)c < 32) || c == 127)
      c = ' ';
  return result;
}
