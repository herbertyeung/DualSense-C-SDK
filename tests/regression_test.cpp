#include "regression.h"

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
using namespace regression;

void check(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

void detectors() {
  const Log fixture{
      {0, "hid", "connected", 1}, {100, "xinput", "connected", 1},
      {100000, "hid", "a", 1}, {105000, "xinput", "a", 1},
      {110000, "xinput", "a", 0}, {115000, "xinput", "a", 1},
      {150000, "hid", "a", 0}, {151000, "xinput", "a", 0},
      {300000, "hid", "b", 1}, {350000, "hid", "b", 0},
      {500000, "hid", "connected", 0}, {550000, "xinput", "connected", 0},
      {900000, "hid", "connected", 1}, {910000, "hid", "ly", 129},
      {1000000, "hid", "x", 1}, {1100000, "hid", "x", 0}};
  std::stringstream jsonl;
  for (const auto& event : fixture) write_event(jsonl, event);
  std::ostringstream out;
  const auto result = analyze(read_log(jsonl), out, 30000);
  std::cout << out.str();
  check(result.comparable && result.findings == 5, "unexpected number of findings");
  for (const auto* expected : {"double_fire_candidate hid+xinput a us=105000", "xinput_minus_hid_us=5000",
                               "repeat xinput a us=115000", "missing_xinput hid b us=300000",
                               "reconnect_failed hid x us=1000000", "missing_xinput hid x us=1000000"})
    check(out.str().find(expected) != std::string::npos, expected);

  std::ostringstream recovery;
  const Log healthy{{0, "hid", "connected", 0}, {50, "xinput", "a", 1}, {100, "hid", "connected", 1},
                    {200, "hid", "ps", 1}, {400, "hid", "lx", 127},
                    {550, "hid", "a", 1}};
  check(analyze(healthy, recovery, 500).findings == 1 &&
        recovery.str().find("xinput_minus_hid_us=-500") != std::string::npos, "reverse sampling order");

  std::ostringstream outside;
  check(analyze({{0, "hid", "a", 1}, {30001, "xinput", "a", 1}}, outside, 30000).findings == 1 &&
        outside.str().find("missing_xinput") != std::string::npos, "outside pairing window");
  std::ostringstream held;
  check(analyze({{0, "hid", "a", 1}, {100, "xinput", "a", 1},
                 {200, "xinput", "a", 0}, {200000, "xinput", "a", 1}}, held, 30000).findings == 2 &&
        held.str().find("repeat xinput a us=200000") != std::string::npos, "virtual auto-repeat");
  check(held.str().find("xinput_unobserved") == std::string::npos, "visible XInput");
  std::ostringstream analog;
  const auto single = analyze({{0, "hid", "connected", 0}, {1, "hid", "connected", 1},
                               {10, "hid", "rt", 200}, {20, "hid", "a", 1}}, analog, 30000);
  check(!single.comparable && single.findings == 0 &&
        analog.str().find("xinput_unobserved") != std::string::npos, "HID only");
  std::ostringstream repeat;
  const auto repeated = analyze({{0, "hid", "b", 1}, {100, "hid", "b", 1}}, repeat, 30000);
  check(!repeated.comparable && repeated.findings == 1 &&
        repeat.str().find("repeat hid b") != std::string::npos, "single-layer repeat");
  std::ostringstream trigger;
  const auto loss = analyze({{0, "xinput", "rt", 180}, {100, "hid", "connected", 0},
                             {200, "hid", "connected", 1}, {300, "hid", "rt", 180},
                             {400, "hid", "connected", 0}, {500, "hid", "connected", 1},
                             {600, "hid", "lt", 190}}, trigger, 30000);
  check(loss.findings == 2 &&
        trigger.str().find("reconnect_failed hid rt us=300") != std::string::npos &&
        trigger.str().find("reconnect_failed hid lt us=600") != std::string::npos,
        "consecutive failed reconnects");
}

void comparison() {
  const Log original{{0, "hid", "a", 1}, {100000, "hid", "a", 1},
                     {150000, "xinput", "lx", -32768}, {200000, "hid", "rt", 10}};
  std::stringstream baseline;
  write_baseline(baseline, original);
  const auto loaded = read_log(baseline);
  std::ostringstream out;
  check(diff(loaded, original, out, 0) == 0, "baseline round trip");
  const Log current{{100000, "hid", "a", 1}, {160000, "xinput", "lx", -32768},
                    {170000, "hid", "b", 1}, {220000, "hid", "rt", 10}};
  check(diff(loaded, current, out, 10000) == 3, "diff count");
  for (const auto* expected : {"missing hid a value=1 us=0", "added hid b value=1 us=170000",
                               "timing hid rt value=10 us=220000 delta_us=20000"})
    check(out.str().find(expected) != std::string::npos, expected);
  for (const auto* invalid : {"", "[{}", "{}", R"({"us":3,"source":"hid","control":"a","value":1} junk)"}) {
    std::istringstream in(invalid);
    try {
      read_log(in);
    } catch (const std::runtime_error&) {
      continue;
    }
    throw std::runtime_error("accepted malformed input");
  }
}
}  // namespace

int main() {
  try {
    detectors();
    comparison();
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
