#pragma once
#include <cmath>
#include <cstdio>
#include <cstddef>

enum class SensorError {
  None,
  NoDevice,
  WrongFamily,
  NoResponse,
  Disconnected,
  PowerOn,
  OutOfRange,
};

struct SensorReading {
  float value;
  SensorError error;
  unsigned char family;
  SensorReading(float v = NAN, SensorError e = SensorError::NoDevice,
                unsigned char f = 0)
      : value(v), error(e), family(f) {}
  bool ok() const { return error == SensorError::None; }
};

inline void formatSensorError(const SensorReading &reading, char *out,
                              size_t size) {
  if (!out || !size)
    return;
  switch (reading.error) {
  case SensorError::None:
    out[0] = 0;
    break;
  case SensorError::NoDevice:
    std::snprintf(out, size, "no device found on 1-Wire bus");
    break;
  case SensorError::WrongFamily:
    std::snprintf(out, size, "first device is not DS18B20 (family 0x%02X)",
                  reading.family);
    break;
  case SensorError::NoResponse:
    std::snprintf(out, size, "no response from sensor");
    break;
  case SensorError::Disconnected:
    std::snprintf(out, size, "sensor disconnected or CRC error");
    break;
  case SensorError::PowerOn:
    std::snprintf(out, size,
                  "value 85 C (power-on reset or conversion in progress)");
    break;
  case SensorError::OutOfRange:
    if (std::isnan(reading.value))
      std::snprintf(out, size, "invalid temperature value");
    else
      std::snprintf(out, size, "value out of range: %.2f C",
                    (double)reading.value);
    break;
  }
}
