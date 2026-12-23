#pragma once

struct Cycles {
  unsigned failures = 0;
  bool record(bool measured, bool delivered, unsigned limit) {
    failures = measured && delivered ? 0 : failures + 1;
    return failures >= limit;
  }
};
