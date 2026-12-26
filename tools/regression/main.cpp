#include "regression.h"

#ifdef _WIN32
#include <windows.h>
#endif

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

Log load(const fs::path& file) {
  std::ifstream in(file);
  if (!in) throw std::runtime_error(std::string("Cannot read ") + file.u8string());
  return read_log(in);
}

void save(const fs::path& file, const Log& events) {
  std::ofstream out(file);
  out.exceptions(std::ios::failbit | std::ios::badbit);
  write_baseline(out, events);
  out.close();
}

int run(int argc, fs::path::value_type** argv) {
  const auto command = argc > 1 ? fs::path(argv[1]).u8string() : "";
#ifdef _WIN32
  if (command == "record" && argc >= 3 && argc <= 6) {
    const int seconds = argc >= 4 ? argument(fs::path(argv[3]).u8string(), 1, 86400) : 30;
    const auto selection = argc >= 5 ? fs::path(argv[4]).u8string() : "auto";
    const int slot = selection == "auto" ? -1 : argument(selection, 0, 3);
    if (argc == 6) require_distinct(argv[2], argv[5]);
    const fs::path output(argv[2]);
    const auto destination = fs::is_symlink(output) ? fs::canonical(output) : fs::absolute(output);
    wchar_t temporary[MAX_PATH]{};
    // GetTempFileNameW reserves 14 characters even for a short destination.
    // Keep the staging file on the same volume for the final rename.
    auto directory = destination.parent_path();
    while (directory.native().size() > MAX_PATH - 14 && directory.has_relative_path())
      directory = directory.parent_path();
    if (!GetTempFileNameW(directory.c_str(), L"ds5", 0, temporary))
      throw std::runtime_error("Cannot create temporary recording in " + directory.u8string());
    try {
      std::ofstream out{fs::path(temporary)};
      if (!out) throw std::runtime_error("Cannot write temporary recording");
      record(out, seconds, slot);
      out.close();
      if (!out) throw std::runtime_error("Log write failed");
    } catch (...) {
      DeleteFileW(temporary);
      throw;
    }
    std::error_code error;
    fs::rename(temporary, destination, error);
    if (error)
      throw std::runtime_error("Cannot replace " + destination.u8string() + ": " + error.message() +
                               ". Completed recording saved at " + fs::path(temporary).u8string());
    if (argc == 6) require_distinct(destination, argv[5]);
    if (argc == 6) save(argv[5], load(destination));
    return 0;
  }
#endif
  if (command == "baseline" && argc == 4) {
    require_distinct(argv[2], argv[3]);
    save(argv[3], load(argv[2]));
    return 0;
  }
  if (command == "analyze" && (argc == 3 || argc == 4)) {
    const int window = argc == 4 ? argument(fs::path(argv[3]).u8string(), 0, 10000) : 30;
    const auto result = analyze(load(argv[2]), std::cout, window * 1000);
    std::cout << "findings=" << result.findings << '\n';
    if (!result.comparable) return 3;
    return result.findings ? 1 : 0;
  }
  if (command == "diff" && (argc == 4 || argc == 5)) {
    const int tolerance = argc == 5 ? argument(fs::path(argv[4]).u8string(), 0, 10000) : 10;
    const auto count = diff(load(argv[2]), load(argv[3]), std::cout, tolerance * 1000);
    std::cout << "changes=" << count << '\n';
    return count ? 1 : 0;
  }
  std::cerr << "dualsense_regression commands:\n"
               "  record LOG.jsonl [SECONDS [auto|SLOT [BASELINE.json]]] (Windows USB)\n"
               "  baseline LOG.jsonl BASELINE.json\n"
               "  analyze LOG [WINDOW_MS]\n"
               "  diff BASELINE LOG [TOLERANCE_MS]\n";
  return command == "--help" ? 0 : 2;
}
}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
  try {
    return run(argc, argv);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
}
