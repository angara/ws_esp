#include "config.h"
#include "cycle.h"
#include "response.h"
#include "sensor.h"
#include <DallasTemperature.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <ws_version.h>

RTC_NOINIT_ATTR uint32_t marker;
constexpr uint32_t failureMark = 0x57534546;
String hwid, boot;
bool ready = false, confirmReset = false;
volatile bool logging = true;
SemaphoreHandle_t bus, output;
uint64_t secondsUp() { return esp_timer_get_time() / 1000000; }
String reason() {
  auto r = esp_reset_reason();
  bool failed = marker == failureMark;
  marker = 0;
  switch (r) {
  case ESP_RST_POWERON:
    return "power";
  case ESP_RST_EXT:
    return "reset";
  case ESP_RST_SW:
    return failed ? "failures" : "software";
  case ESP_RST_PANIC:
    return "panic";
  case ESP_RST_BROWNOUT:
    return "brownout";
  case ESP_RST_WDT:
  case ESP_RST_INT_WDT:
  case ESP_RST_TASK_WDT:
    return "watchdog";
  default:
    return "unknown";
  }
}
void line(String s) {
  xSemaphoreTake(output, portMAX_DELAY);
  Serial.println(s);
  xSemaphoreGive(output);
}
void prompt() {
  xSemaphoreTake(output, portMAX_DELAY);
  Serial.print("> ");
  xSemaphoreGive(output);
}
void event(String s) {
  if (logging)
    line("# " + String((unsigned long)secondsUp()) + " " + s);
}
void blink(int n) {
  if (!cfg.num(LED_ON_CFG))
    return;
  while (n--) {
    digitalWrite(led, active);
    delay(90);
    digitalWrite(led, !active);
    delay(120);
  }
}
SensorReading temperature() {
  OneWire wire(cfg.num(PIN));
  DallasTemperature ds(&wire);
  SensorReading result;
  for (int i = 0; i < 3; i++) {
    if (i)
      delay(2000);
    ds.begin();
    DeviceAddress addr;
    if (!ds.getAddress(addr, 0)) {
      result = {NAN, SensorError::NoDevice, 0};
      continue;
    }
    if (addr[0] != 0x28) {
      result = {NAN, SensorError::WrongFamily, addr[0]};
      continue;
    }
    if (!ds.requestTemperaturesByAddress(addr)) {
      result = {NAN, SensorError::NoResponse, addr[0]};
      continue;
    }
    float t = ds.getTempC(addr);
    if (t == DEVICE_DISCONNECTED_C || isnan(t)) {
      result = {t, SensorError::Disconnected, addr[0]};
      continue;
    }
    if (t == 85) {
      result = {t, SensorError::PowerOn, addr[0]};
      continue;
    }
    if (t < -55 || t > 125) {
      result = {t, SensorError::OutOfRange, addr[0]};
      continue;
    }
    return {t, SensorError::None, addr[0]};
  }
  return result;
}
bool wifi() {
  if (WiFi.status() == WL_CONNECTED)
    return true;
  WiFi.disconnect();
  WiFi.begin(cfg.v[SSID].c_str(), cfg.v[PASS].c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 30000)
    delay(100);
  return WiFi.status() == WL_CONNECTED;
}
String encode(String s) {
  String out;
  for (unsigned i = 0; i < s.length(); i++) {
    unsigned char c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.')
      out += (char)c;
    else {
      char b[4];
      snprintf(b, sizeof b, "%%%02X", c);
      out += b;
    }
  }
  return out;
}
struct Measurement {
  uint64_t measured = 0, next = 0;
  float temperature = NAN;
  String sensor;
  int rssi = 0;
  bool connected = false, delivered = false;
  unsigned failures = 0;
  String status = "Not attempted", response;
};
Measurement last;

void showLast() {
  xSemaphoreTake(output, portMAX_DELAY);
  Measurement m = last;
  xSemaphoreGive(output);
  if (!m.measured) {
    line("No measurements yet");
    return;
  }
  uint64_t now = secondsUp();
  line("Measured: " + String((unsigned long)(now - m.measured)) + " s ago");
  line(isnan(m.temperature)
           ? "Sensor: " + (m.sensor.length() ? m.sensor : String("read error"))
           : "Temperature: " + String(m.temperature, 4) + " C");
  line(m.connected ? "RSSI: " + String(m.rssi) + " dBm"
                   : String("WiFi: disconnected"));
  line("Server: " + m.status);
  if (m.response.length())
    line("Response: " + m.response);
  line(m.delivered ? "Delivered: yes" : "Delivered: no");
  if (m.failures)
    line("Failures: " + String(m.failures) + "/" + cfg.v[LIMIT]);
  line("Next measurement: " +
       String((unsigned long)(m.next > now ? m.next - now : 0)) + " s");
}

bool captureResponse(HTTPClient &http, int code, Measurement &m) {
  auto &stream = http.getStream();
  int remaining = http.getSize();
  uint32_t start = millis();
  bool complete = remaining == 0;
  auto next = [&]() -> int {
    while (!complete && millis() - start < 20000) {
      if (stream.available()) {
        int c = stream.read();
        if (c < 0)
          continue;
        if (remaining > 0 && --remaining == 0)
          complete = true;
        return c;
      }
      if (!stream.connected()) {
        complete = remaining < 0;
        break;
      }
      delay(1);
    }
    return -1;
  };
  auto reply = parseResponse(next, cfg.v[PASS].c_str(), cfg.v[AUTH].c_str());
  m.response = !complete && reply.parsed ? "(incomplete response)" : reply.text;
  if (reply.truncated && complete)
    m.response += " [truncated]";
  bool ok = code == 200 && complete && reply.accepted;
  event("Response: " + m.response);
  return ok;
}

bool request(float t, Measurement *measurement = nullptr) {
  bool probe = !measurement;
  String url = cfg.v[URL];
  if (!probe) {
    url += "?hwid=" + encode(hwid) +
           "&uptime=" + String((unsigned long)secondsUp());
    url += "&rssi=" + String(measurement->rssi) + "&ver=" + encode(WS_VERSION) +
           "&boot=" + boot;
    url += isnan(t) ? String("&err=read_t") : "&t=" + String(t, 4);
  }
  WiFiClient plain;
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  tls.setHandshakeTimeout(20);
  http.useHTTP10(true);
  http.setConnectTimeout(20000);
  http.setTimeout(20000);
  WiFiClient &client =
      url.startsWith("https:") ? static_cast<WiFiClient &>(tls) : plain;
  if (!http.begin(client, url)) {
    if (measurement) {
      measurement->status = "HTTP initialization failed";
      event(measurement->status);
    }
    return false;
  }
  if (!probe && cfg.v[USER].length())
    http.setAuthorization(cfg.v[USER].c_str(), cfg.v[AUTH].c_str());
  int code = http.GET();
  String status =
      code > 0 ? "HTTP " + String(code) : "Transport error " + String(code);
  bool ok = code > 0;
  if (probe)
    line("Server: " + status);
  else {
    measurement->status = status;
    event(status);
    ok = ok && captureResponse(http, code, *measurement);
    if (code == 200 && !ok)
      event("Invalid response or server error");
  }
  http.end();
  return ok;
}
void restart() {
  Serial.flush();
  delay(100);
  ESP.restart();
}
void cycleTask(void *) {
  esp_task_wdt_add(nullptr);
  Cycles cycles;
  uint64_t next = 10;
  for (;;) {
    esp_task_wdt_reset();
    if (secondsUp() < next || xSemaphoreTake(bus, 0) != pdTRUE) {
      delay(100);
      continue;
    }
    next = secondsUp() + cfg.num(PERIOD);
    blink(1);
    SensorReading reading = temperature();
    float t = reading.ok() ? reading.value : NAN;
    Measurement m;
    m.measured = secondsUp();
    m.next = next;
    m.temperature = t;
    if (!reading.ok()) {
      char reason[80];
      formatSensorError(reading, reason, sizeof(reason));
      m.sensor = reason;
      event("Sensor: " + m.sensor);
      blink(3);
    } else
      event("Temperature " + String(t, 4));
    m.connected = wifi();
    if (m.connected) {
      m.rssi = WiFi.RSSI();
      event("RSSI " + String(m.rssi));
    } else
      event("WiFi timeout");
    bool sent = m.connected && request(t, &m);
    if (!sent)
      blink(4);
    bool reset = cycles.record(!isnan(t), sent, cfg.num(LIMIT));
    m.delivered = sent && !isnan(t);
    m.failures = cycles.failures;
    xSemaphoreTake(output, portMAX_DELAY);
    last = m;
    xSemaphoreGive(output);
    if (!cycles.failures)
      blink(2);
    else {
      event("Failures " + String(cycles.failures) + "/" + cfg.v[LIMIT]);
      if (reset) {
        marker = failureMark;
        restart();
      }
    }
    xSemaphoreGive(bus);
  }
}
void info() {
  line("Version: " WS_VERSION);
  line("Board: " + String(board));
  line("HWID: " + hwid);
  line("Uptime: " + String((unsigned long)secondsUp()) + " s");
  line("Boot: " + boot);
}
String command(String cmd) {
  bool confirmed = confirmReset && cmd == "yes";
  confirmReset = false;
  if (cmd == "help")
    line("info last show get KEY set KEY=value save cancel temp check log "
         "on/off "
         "restart factory-reset");
  else if (cmd == "info")
    info();
  else if (cmd == "last")
    showLast();
  else if (cmd == "show" || cmd.startsWith("get ") || cmd.startsWith("set ")) {
    bool set = cmd.startsWith("set ");
    int pos = cmd.indexOf('=');
    if (set && pos < 5)
      return "ERR Expected KEY=value";
    String key = cmd.substring(4, set ? pos : cmd.length());
    for (int i = 0; i < COUNT; i++) {
      if (cmd != "show" && key != keys[i])
        continue;
      if (set) {
        String old = pending.v[i];
        pending.v[i] = cmd.substring(pos + 1);
        if (!pending.valid(i)) {
          pending.v[i] = old;
          return "ERR Invalid " + key;
        }
      } else {
        String value = pending.v[i];
        if ((i == PASS || i == AUTH) && value.length())
          value = "********";
        line(String(keys[i]) + "=" + value);
      }
      if (cmd != "show")
        return "OK";
    }
    if (cmd != "show")
      return "ERR Unknown key";
  } else if (cmd == "cancel")
    pending = cfg;
  else if (cmd == "log on" || cmd == "log off")
    logging = cmd == "log on";
  else if (cmd == "factory-reset") {
    confirmReset = true;
    line("Confirm with yes");
  } else if (cmd == "save" || cmd == "restart" || confirmed) {
    if (cmd == "save" && (!pending.valid() || !pending.save()))
      return "ERR Cannot save configuration";
    if (confirmed && !prefs.clear())
      return "ERR Cannot clear configuration";
    line("OK");
    restart();
  } else if (cmd == "temp" || cmd == "check") {
    if (!ready)
      return "ERR Not configured";
    if (xSemaphoreTake(bus, pdMS_TO_TICKS(70000)) != pdTRUE)
      return "ERR Busy";
    esp_task_wdt_reset();
    SensorReading reading = temperature();
    float t = reading.ok() ? reading.value : NAN;
    bool ok = reading.ok();
    if (ok)
      line("Temperature: " + String(t, 4) + " C");
    else {
      char reason[80];
      formatSensorError(reading, reason, sizeof(reason));
      line("Sensor: " + String(reason));
    }
    if (cmd == "check") {
      info();
      if (wifi()) {
        line("WiFi: " + WiFi.localIP().toString() + " RSSI " +
             String(WiFi.RSSI()));
        ok = request(t) && ok;
      } else {
        line("WiFi: disconnected");
        ok = false;
      }
    }
    xSemaphoreGive(bus);
    if (!ok)
      return "ERR Check failed";
  } else
    return "ERR Unknown command";
  return "OK";
}
void setup() {
  Serial.begin(115200);
  boot = reason();
  pinMode(led, OUTPUT);
  digitalWrite(led, !active);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  hwid = WiFi.macAddress();
  hwid.replace(":", "");
  hwid.toLowerCase();
  ready = prefs.begin("wsesp", false) && cfg.load();
  if (!ready)
    cfg = Config();
  pending = cfg;
  if (cfg.v[ID].length())
    hwid = cfg.v[ID];
  bus = xSemaphoreCreateMutex();
  output = xSemaphoreCreateMutex();
  if (!bus || !output)
    restart();
  event("Version: " WS_VERSION);
  esp_task_wdt_init(120, true);
  esp_task_wdt_add(nullptr);
  if (ready &&
      xTaskCreate(cycleTask, "sensor", 12288, nullptr, 1, nullptr) != pdPASS)
    restart();
  prompt();
}
void loop() {
  esp_task_wdt_reset();
  static String input;
  static bool overflow = false;
  if (!ready)
    digitalWrite(led, millis() % 300 < 150 ? active : !active);
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (!input.length() && !overflow)
        continue;
      line(overflow ? String("ERR Line too long") : command(input));
      input = "";
      overflow = false;
      prompt();
    } else if (c == 8 || c == 127) {
      if (input.length())
        input.remove(input.length() - 1);
    } else if (input.length() < 300 && c)
      input += c;
    else
      overflow = true;
  }
  delay(5);
}
