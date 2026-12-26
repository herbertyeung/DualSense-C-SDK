#include "regression.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace regression;
namespace fs = std::filesystem;

void require_distinct(const fs::path& log, const fs::path& baseline) {
  if (fs::absolute(log).lexically_normal() == fs::absolute(baseline).lexically_normal() ||
      (fs::exists(log) && fs::exists(baseline) && fs::equivalent(log, baseline)))
    throw std::runtime_error("Choose separate log and baseline paths");
}

int argument(std::string_view text, int min_value, int max_value) {
  int value{};
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || value < min_value || value > max_value)
    throw std::runtime_error("Expected integer in range " + std::to_string(min_value) + ".." +
                             std::to_string(max_value));
  return value;
}

Log load(const char* file) {
  std::ifstream in(file);
  if (!in) throw std::runtime_error(std::string("Cannot read ") + file);
  return read_log(in);
}

void save(const char* file, const Log& events) {
  std::ofstream out(file);
  out.exceptions(std::ios::failbit | std::ios::badbit);
  write_baseline(out, events);
  out.close();
}

int run(int argc, char** argv) {
  const std::string_view command = argc > 1 ? argv[1] : "";
#ifdef _WIN32
  if (command == "record" && argc >= 3 && argc <= 6) {
    const int seconds = argc >= 4 ? argument(argv[3], 1, 86400) : 30;
    const int slot = argc >= 5 ? argument(argv[4], 0, 3) : 0;
    if (argc == 6) require_distinct(argv[2], argv[5]);
    std::ofstream out(argv[2]);
    if (!out) throw std::runtime_error(std::string("Cannot write ") + argv[2]);
    if (argc == 6) require_distinct(argv[2], argv[5]);
    record(out, seconds, slot);
    out.close();
    if (!out) throw std::runtime_error("Log write failed");
    if (argc == 6) save(argv[5], load(argv[2]));
    return 0;
  }
#endif
  if (command == "baseline" && argc == 4) {
    require_distinct(argv[2], argv[3]);
    save(argv[3], load(argv[2]));
    return 0;
  }
  if (command == "analyze" && (argc == 3 || argc == 4)) {
    const int window = argc == 4 ? argument(argv[3], 0, 10000) : 30;
    const auto count = analyze(load(argv[2]), std::cout, window * 1000);
    std::cout << "findings=" << count << '\n';
    return count ? 1 : 0;
  }
  if (command == "diff" && (argc == 4 || argc == 5)) {
    const int tolerance = argc == 5 ? argument(argv[4], 0, 10000) : 10;
    const auto count = diff(load(argv[2]), load(argv[3]), std::cout, tolerance * 1000);
    std::cout << "changes=" << count << '\n';
    return count ? 1 : 0;
  }
  std::cerr << "dualsense_regression commands:\n"
               "  record LOG.jsonl [SECONDS [SLOT [BASELINE.json]]] (Windows USB)\n"
               "  baseline LOG.jsonl BASELINE.json\n"
               "  analyze LOG [WINDOW_MS]\n"
               "  diff BASELINE LOG [TOLERANCE_MS]\n";
  return command == "--help" ? 0 : 2;
}
}  // namespace

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
}
