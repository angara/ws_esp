#include "cycle.h"
#include <cassert>
#include <sstream>

int main() {
  for (auto s : {"{}", "{\"ok\":[\"t: 0\"]}", "{\"err\":[]}"}) {
    std::istringstream input(s);
    assert(accepted(input));
  }
  for (auto s : {"", "not json", "[]", "{\"err\":[\"too_frequent\"]}",
                 "{\"ok\":true,\"err\":\"reset\"}"}) {
    std::istringstream input(s);
    assert(!accepted(input));
  }
  Cycles cycles;
  assert(!cycles.record(false, false, 5));
  assert(cycles.failures == 1);
  assert(!cycles.record(true, true, 5));
  assert(cycles.failures == 0);
  for (int i = 1; i <= 5; i++)
    assert(cycles.record(i % 2, !(i % 2), 5) == (i == 5));
}
