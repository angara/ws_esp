#include "sensor.h"
#include <cassert>
#include <cstring>
#include <string>

static std::string message(SensorReading reading) {
  char buffer[96];
  formatSensorError(reading, buffer, sizeof(buffer));
  return buffer;
}

int main() {
  assert(SensorReading{}.error == SensorError::NoDevice);
  SensorReading good;
  good.error = SensorError::None;
  good.value = 23.1875f;
  good.family = 0x28;
  assert(good.ok() && message(good).empty());

  assert(message({0, SensorError::NoDevice, 0}) ==
         "no device found on 1-Wire bus");
  assert(message({0, SensorError::WrongFamily, 0x10}) ==
         "first device is not DS18B20 (family 0x10)");
  assert(message({0, SensorError::NoResponse, 0x28}) ==
         "no response from sensor");
  assert(message({-127, SensorError::Disconnected, 0x28}) ==
         "sensor disconnected or CRC error");
  assert(message({85, SensorError::PowerOn, 0x28}) ==
         "value 85 C (power-on reset or conversion in progress)");
  assert(message({-200, SensorError::OutOfRange, 0x28}) ==
         "value out of range: -200.00 C");
  assert(message({NAN, SensorError::OutOfRange, 0x28}) ==
         "invalid temperature value");

  char buffer[8];
  formatSensorError({85, SensorError::PowerOn, 0x28}, buffer, sizeof(buffer));
  assert(std::strlen(buffer) < sizeof(buffer));
  formatSensorError({85, SensorError::PowerOn, 0x28}, nullptr, 0);
}
