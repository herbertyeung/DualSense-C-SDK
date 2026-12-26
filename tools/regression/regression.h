#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace regression {
struct Event {
  int64_t us;
  std::string source;
  std::string control;
  int value;
};
using Log = std::vector<Event>;

void write_event(std::ostream& out, const Event& event);
void write_baseline(std::ostream& out, const Log& events);
Log read_log(std::istream& in);
struct Analysis {
  size_t findings;
  bool comparable;
};
Analysis analyze(const Log& events, std::ostream& out, int64_t window_us);
size_t diff(const Log& baseline, const Log& current, std::ostream& out, int64_t tolerance_us);
void record(std::ostream& out, int seconds, int slot);
}  // namespace regression
