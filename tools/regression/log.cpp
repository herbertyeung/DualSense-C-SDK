#include "regression.h"

#include <charconv>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace regression {
namespace {
void object(std::ostream& out, const Event& event) {
  out << R"({"us":)" << event.us << R"(,"source":")" << event.source
      << R"(","control":")" << event.control << R"(","value":)" << event.value << '}';
}

// Both formats use the same flat schema. Only ASCII identifiers and integers
// are emitted, so no string escapes or floating point conversions are needed.
struct Reader {
  std::istream& in;

  bool take(char ch) {
    in >> std::ws;
    if (in.peek() != ch) return false;
    in.get();
    return true;
  }

  void expect(char ch) {
    if (!take(ch)) throw std::runtime_error(std::string("Expected ") + ch);
  }

  std::string identifier() {
    expect('"');
    std::string result;
    while (true) {
      int c = in.get();
      if (c == '"' && !result.empty()) return result;
      if (result.size() >= 32 || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
        throw std::runtime_error("Invalid identifier");
      result.push_back(static_cast<char>(c));
    }
  }

  template<class T>
  T number() {
    in >> std::ws;
    std::string digits;
    if (in.peek() == '-') digits += static_cast<char>(in.get());
    if (in.peek() == '0') {
      digits += static_cast<char>(in.get());
    } else {
      while (in.peek() >= '0' && in.peek() <= '9' && digits.size() < 20)
        digits += static_cast<char>(in.get());
    }
    T value{};
    if (std::from_chars(digits.data(), digits.data() + digits.size(), value).ec != std::errc{})
      throw std::runtime_error("Invalid integer");
    return value;
  }

  Event event() {
    Event result{-1, {}, {}, 0};
    expect('{');
    bool has_value = false;
    for (int i = 0; i < 4; ++i) {
      if (i) expect(',');
      const auto key = identifier();
      expect(':');
      if (key == "us") result.us = number<int64_t>();
      else if (key == "source") result.source = identifier();
      else if (key == "control") result.control = identifier();
      else if (key == "value") {
        result.value = number<int>();
        has_value = true;
      }
    }
    expect('}');
    if (result.us < 0 || (result.source != "hid" && result.source != "xinput") ||
        result.control.empty() || !has_value)
      throw std::runtime_error("Invalid event fields");
    return result;
  }
};
}  // namespace

void write_event(std::ostream& out, const Event& event) {
  object(out, event);
  out << '\n';
}

void write_baseline(std::ostream& out, const Log& events) {
  out << "[\n";
  for (size_t i = 0; i < events.size(); ++i) {
    if (i) out << ",\n";
    object(out, events[i]);
  }
  out << "\n]\n";
}

Log read_log(std::istream& in) {
  Reader reader{in};
  Log events;
  const bool array = reader.take('[');
  try {
    do {
      auto event = reader.event();
      if (!events.empty() && event.us < events.back().us)
        throw std::runtime_error("Timestamps out of order");
      events.push_back(event);
    } while (array ? reader.take(',') : (in >> std::ws).peek() == '{');
    if (array) reader.expect(']');
    if (in.bad() || (in >> std::ws).peek() != EOF) throw std::runtime_error("Trailing data or read error");
  } catch (const std::runtime_error& error) {
    throw std::runtime_error("Event " + std::to_string(events.size() + 1) + ": " + error.what());
  }
  return events;
}
}  // namespace regression
