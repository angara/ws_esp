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
  auto checkPreview = [](std::string body, std::string expected, bool ok,
                         bool truncated) {
    std::istringstream input(body);
    auto next = [&]() { return input.get(); };
    ResponseReader<decltype(next)> reader(next);
    assert(accepted(reader) == ok);
    reader.finish();
    assert(reader.preview == expected);
    assert(reader.truncated == truncated);
  };
  checkPreview("", "", false, false);
  checkPreview("{}\r\n", "{}  ", true, false);
  checkPreview("bad\nOK\n", "bad OK ", false, false);
  checkPreview("{}" + std::string(1022, ' '), "{}" + std::string(1022, ' '),
               true, false);
  std::string prefix = "{" + std::string(1023, ' ');
  checkPreview(prefix + R"("err":["rejected"]})", prefix, false, true);
  checkPreview(prefix + R"("err":[]})", prefix, true, true);
  std::string bytes(1023, 'x');
  checkPreview(bytes + "\xc2\xb0", bytes, false, true);
  Cycles cycles;
  assert(!cycles.record(false, false, 5));
  assert(cycles.failures == 1);
  assert(!cycles.record(true, true, 5));
  assert(cycles.failures == 0);
  for (int i = 1; i <= 5; i++)
    assert(cycles.record(i % 2, !(i % 2), 5) == (i == 5));
}
