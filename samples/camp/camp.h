#pragma once

#include <dualsense/dualsense.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <sstream>
#include <string>

namespace camp {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Command {
  int active = 0, feedback = 0, mic = 0, sound = 0;
  int heat = 0, wind = 0, stage = 0, actions = 0, rain = 0;
  unsigned session = 0;
  int arcade = 0;

  bool read(const std::string& values) {
    std::istringstream stream(values);
    if (!(stream >> active >> feedback >> mic >> sound >> heat >> wind >> stage >> actions >> rain >> session))
      return false;
    stream >> std::ws;
    arcade = 0;
    if (!stream.eof()) {
      if (!(stream >> arcade) || arcade < 0 || arcade > 3 || (arcade && mic)) return false;
      stream >> std::ws;
    }
    return stream.eof() && (active | feedback | mic | sound) >= 0 && (active | feedback | mic | sound) <= 1 &&
           heat >= 0 && heat <= 100 && wind >= -100 && wind <= 100 && stage >= 0 && stage <= 3 &&
           actions >= 0 && actions <= 255 && rain >= 0 && rain <= 100;
  }
};

struct Frame {
  bool on = false;
  unsigned session = 0, pressed = 0;
  int dpad = DS5_DPAD_NONE, gesture = 0, battery = 0, contacts = 0, fault = 0;
  bool jack = false, mic = false, pull = false;
  float lx = 0, ly = 0, rx = 0, ry = 0, l = 0, r = 0, x = 0, y = 0, tilt = 0, pitch = 0, level = 0;

  std::string json() const {
    std::ostringstream out;
    out.precision(5);
    out << "{\"on\":" << on << ",\"session\":" << session << ",\"p\":" << pressed
        << ",\"d\":" << dpad << ",\"g\":" << gesture << ",\"battery\":" << battery
        << ",\"n\":" << contacts << ",\"fault\":" << fault << ",\"jack\":" << jack
        << ",\"lx\":" << lx << ",\"ly\":" << ly << ",\"rx\":" << rx << ",\"ry\":" << ry
        << ",\"l\":" << l << ",\"r\":" << r << ",\"pull\":" << pull
        << ",\"x\":" << x << ",\"y\":" << y << ",\"tilt\":" << tilt << ",\"pitch\":" << pitch
        << ",\"mic\":" << mic << ",\"level\":" << level << "}";
    return out.str();
  }
};

class Link {
 public:
  Frame exchange(Command next, Clock::time_point now) {
    std::lock_guard<std::mutex> lock(mutex_);
    seen_ = now;
    if (next.session != frame_.session || !next.active || !frame_.on) next = {};
    else if (pending_.arcade == next.arcade) next.actions |= pending_.actions;
    pending_ = next;
    const auto result = frame_;
    frame_.pressed = frame_.gesture = 0;
    frame_.pull = false;
    frame_.dpad = DS5_DPAD_NONE;
    return result;
  }

  Command update(Frame state, Clock::time_point now) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (now - seen_ > 900ms || !state.on || frame_.session != state.session) pending_ = {};
    else {
      state.pressed |= frame_.pressed;
      // A short R2 squeeze can start and end between two browser frames.
      state.pull = frame_.pull || (state.r >= .54f && frame_.r < .54f);
      if (!state.gesture) state.gesture = frame_.gesture;
      if (state.dpad == DS5_DPAD_NONE) state.dpad = frame_.dpad;
    }
    frame_ = state;
    auto result = pending_;
    pending_.actions = 0;
    return result;
  }

 private:
  std::mutex mutex_;
  Frame frame_;
  Command pending_;
  Clock::time_point seen_{};
};

class Breath {
 public:
  std::atomic<float> level{0};

  static void receive(const void* pcm, uint32_t bytes, const ds5_audio_format*, void* user) {
    static_cast<Breath*>(user)->analyze(static_cast<const int16_t*>(pcm), bytes / sizeof(int16_t));
  }

  void analyze(const int16_t* samples, size_t count) {
    if (!count) return;
    double sum = 0;
    for (size_t i = 0; i < count; ++i) {
      const float sample = samples[i] / 32768.0f;
      dc_ += 0.004f * (sample - dc_);
      const float high = sample - dc_;
      sum += high * high;
    }
    const float rms = static_cast<float>(std::sqrt(sum / count));
    if (rms < noise_ * 2.8f) noise_ += (std::max(0.001f, rms) - noise_) * 0.025f;
    const float air = std::clamp((rms - noise_ * 2.4f) * 8.0f, 0.0f, 1.0f);
    const float last = level.load();
    level = last + (air - last) * (air > last ? 0.22f : 0.08f);
  }

  void reset() { level = dc_ = 0; noise_ = .004f; }

 private:
  float dc_ = 0, noise_ = .004f;
};

void runController(Link& link, const std::atomic<bool>& stop);
}  // namespace camp
