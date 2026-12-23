#include "cycle.h"
#include "response.h"
#include <cassert>
#include <sstream>

Response parse(const std::string &body) {
  std::istringstream input(body);
  return parseResponse([&]() { return input.get(); }, "wifi-test", "auth-test");
}

int main() {
  for (auto s : {"{}", "{\"ok\":[\"t: 0\"]}", "{\"err\":[]}", "{} \t\r\n",
                 R"({"ts":-1.2e+3,"msg":"it's ok","st":0})"})
    assert(parse(s).accepted);
  for (auto s :
       {"", "not json", "[]", "{\"err\":[\"too_frequent\"]}",
        "{\"ok\":true,\"err\":\"reset\"}", "{}garbage", "{}{\"err\":[1]}",
        "{'err':[]}", "{err:[]}", "{\"a\":01}", "{\"a\":1.}", "{\"a\":+1}",
        "{\"a\":1e}", "{\"a\":\"bad\nline\"}"})
    assert(!parse(s).accepted);
  assert(!parse(std::string("{}\0", 3)).accepted);
  assert(!parse("{}" + std::string(1200, ' ') + "x").accepted);
  std::string prefix = "{" + std::string(1023, ' ');
  assert(!parse(prefix + R"("err":["rejected"]})").accepted);
  assert(parse(prefix + R"("err":[]})").accepted);
  assert(std::string(parse("").text) == "(empty)");
  assert(std::string(parse("bad\nOK\n").text) == "(invalid response)");
  auto filtered = parse(
      R"({"auth":"secret","msg":"station not found","params":{"password":"secret"},"hwid":"abcd","token":"secret"})");
  assert(std::string(filtered.text) ==
         R"({"msg":"station not found","hwid":"abcd"})");
  auto hidden = parse(
      R"({"msg":"wifi-\u0074est","err":["auth-test"],"ok":[{"key":"secret"}],"st":42})");
  assert(!hidden.accepted && std::string(hidden.text) == R"({"st":42})");
  std::string start = "{\"msg\":\"" + std::string(1015, 'x');
  assert(!parse(start.substr(0, 1022) + "\"}").truncated);
  auto longText = parse(start + "\xc2\xb0\"}");
  assert(longText.truncated && std::string(longText.text) == start);
  assert(std::string(parse(start + "wifi-test\"}").text) == "{}");
  assert(std::string(parse(R"({"msg":"bad\nOK\rline"})").text).find('\n') ==
         std::string::npos);
  std::istringstream input(R"({"ts":12345678,"msg":"ok"})");
  auto numeric = parseResponse([&]() { return input.get(); }, "12345678", "");
  assert(std::string(numeric.text) == R"({"msg":"ok"})");
  Cycles cycles;
  assert(!cycles.record(false, false, 5));
  assert(cycles.failures == 1);
  assert(!cycles.record(true, true, 5));
  assert(cycles.failures == 0);
  for (int i = 1; i <= 5; i++)
    assert(cycles.record(i % 2, !(i % 2), 5) == (i == 5));
}
