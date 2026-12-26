#include "regression.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <map>
#include <ostream>
#include <tuple>

namespace regression {
namespace {
bool axis(const std::string& control) {
  return control == "lx" || control == "ly" || control == "rx" || control == "ry" ||
         control == "lt" || control == "rt";
}

bool mapped(const std::string& control) {
  return control != "ps" && control != "mute" && control != "touchpad" &&
         control != "l2" && control != "r2";
}

bool active(const Event& event) {
  if (event.control == "lt" || event.control == "rt") return event.value > 30;
  if (!axis(event.control)) return event.value == 1 && mapped(event.control);
  if (event.source == "hid") return event.value < 96 || event.value > 160;
  return event.value < -8192 || event.value > 8192;
}

struct ButtonState {
  bool held = false;
  bool paired = false;
  int64_t last_press = -1;
  std::deque<int64_t> pending;
};

struct Session {
  std::map<std::string, ButtonState> hid, xinput;
  const Event* first_hid = nullptr;
  int64_t last_xinput = -1;
  bool reconnected = false;
};
}  // namespace

Analysis analyze(const Log& events, std::ostream& out, int64_t window_us) {
  const auto xinput_count = std::count_if(events.begin(), events.end(),
                                         [](const Event& e) { return e.source == "xinput"; });
  const auto hid_count = events.size() - xinput_count;
  const bool comparable = xinput_count && hid_count;
  out << "hid_events=" << hid_count << " xinput_events=" << xinput_count << '\n';
  if (!comparable) {
    out << "cross_layer=inconclusive " << (hid_count ? "xinput_unobserved" : "hid_unobserved")
        << " (only same-layer repeats checked)\n";
  }
  bool had_xinput_before_disconnect = false;
  Session session;
  size_t findings = 0;
  auto report = [&](const char* kind, const std::string& source, const std::string& key, int64_t us) {
    ++findings;
    out << kind << ' ' << source << ' ' << key << " us=" << us << '\n';
  };
  auto finish = [&] {
    if (had_xinput_before_disconnect && session.reconnected && session.first_hid &&
        (session.last_xinput < 0 || session.last_xinput < session.first_hid->us - window_us))
      report("reconnect_failed", "hid", session.first_hid->control, session.first_hid->us);
    for (const auto& entry : session.hid) {
      for (auto us : entry.second.pending) report("missing_xinput", "hid", entry.first, us);
    }
  };

  bool disconnected = false;
  for (const auto& event : events) {
    const bool hid = event.source == "hid";
    const auto& key = event.control;
    if (key == "connected") {
      if (hid && !event.value) {
        finish();
        had_xinput_before_disconnect |= session.last_xinput >= 0;
        session = {};
        disconnected = true;
      } else if (hid && disconnected) {
        // Disconnect already cleared the old session. XInput may have arrived first.
        session.reconnected = true;
        disconnected = false;
      } else if (!hid && !event.value) {
        session.xinput.clear();
      }
      continue;
    }
    if (active(event)) {
      if (hid && !session.first_hid) session.first_hid = &event;
      if (!hid) session.last_xinput = event.us;
    }
    if (axis(key)) continue;
    auto& state = (hid ? session.hid : session.xinput)[key];
    if (!event.value) {
      state.held = false;
      continue;
    }
    auto& other = (hid ? session.xinput : session.hid)[key];
    // A virtual auto-repeat can be slower than the debounce window while
    // the original physical press remains held.
    if (state.held || (!hid && other.held && other.paired) ||
        (state.last_press >= 0 && event.us - state.last_press <= window_us))
      report("repeat", event.source, key, event.us);
    state.held = true;
    state.paired = false;
    state.last_press = event.us;
    if (!comparable || !mapped(key)) continue;

    // Match each press once, including when the virtual pad was sampled first.
    auto& opposite = other.pending;
    while (!opposite.empty() && event.us - opposite.front() > window_us) {
      if (!hid) report("missing_xinput", "hid", key, opposite.front());
      opposite.pop_front();
    }
    if (opposite.empty()) {
      state.pending.push_back(event.us);
    } else {
      state.paired = true;
      other.paired = opposite.front() == other.last_press;
      report("double_fire_candidate", "hid+xinput", key, event.us);
      out << "  xinput_minus_hid_us=" << (hid ? opposite.front() - event.us : event.us - opposite.front()) << '\n';
      opposite.pop_front();
    }
  }
  finish();
  return {findings, comparable};
}

size_t diff(const Log& baseline, const Log& current, std::ostream& out, int64_t tolerance_us) {
  using Key = std::tuple<std::string, std::string, int>;
  using Times = std::deque<int64_t>;
  std::map<Key, std::pair<Times, Times>> groups;
  for (const auto& e : baseline) groups[{e.source, e.control, e.value}].first.push_back(e.us);
  for (const auto& e : current) groups[{e.source, e.control, e.value}].second.push_back(e.us);

  size_t changes = 0;
  for (auto& [key, times] : groups) {
    auto& [before, after] = times;
    auto report = [&](const char* kind, int64_t us) {
      ++changes;
      out << kind << ' ' << std::get<0>(key) << ' ' << std::get<1>(key)
          << " value=" << std::get<2>(key) << " us=" << us;
    };
    // Skip surplus occurrences if the next timestamp gives a closer alignment.
    auto surplus = [](const Times& a, const Times& b) {
      return b.empty() || (a.size() > b.size() && std::abs(a[1] - b[0]) < std::abs(a[0] - b[0]));
    };
    while (!before.empty() || !after.empty()) {
      if (surplus(before, after)) {
        report("missing", before.front());
        before.pop_front();
      } else if (surplus(after, before)) {
        report("added", after.front());
        after.pop_front();
      } else {
        const auto delta = after.front() - before.front();
        if (std::abs(delta) > tolerance_us) {
          report("timing", after.front());
          out << " delta_us=" << delta;
        }
        before.pop_front();
        after.pop_front();
        if (std::abs(delta) <= tolerance_us) continue;
      }
      out << '\n';
    }
  }
  return changes;
}
}  // namespace regression
