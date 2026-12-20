/*
  File: dualsense.hpp
  Author: Herbert Yeung
  Purpose: C++ RAII wrapper for the DualSense C SDK.
*/

#ifndef DUALSENSE_DUALSENSE_HPP
#define DUALSENSE_DUALSENSE_HPP

#include <array>
#include <stdexcept>
#include <string>
#include <vector>

#include "dualsense.h"

namespace DualSense {

class Error : public std::runtime_error {
 public:
  explicit Error(const std::string& message) : std::runtime_error(message) {}
};

inline void throwIfFailed(ds5_result result) {
  if (result != DS5_OK) {
    throw Error(ds5_get_last_error());
  }
}

struct Version {
  uint32_t major;
  uint32_t minor;
  uint32_t patch;
};

inline Version runtimeVersion() {
  Version version{};
  ds5_get_version(&version.major, &version.minor, &version.patch);
  return version;
}

inline std::string runtimeVersionString() {
  return ds5_get_version_string();
}

class Context {
 public:
  Context() {
    throwIfFailed(ds5_init(&context_));
  }

  ~Context() {
    ds5_shutdown(context_);
  }

  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;

  Context(Context&& other) noexcept : context_(other.context_) {
    other.context_ = nullptr;
  }

  Context& operator=(Context&& other) noexcept {
    if (this != &other) {
      ds5_shutdown(context_);
      context_ = other.context_;
      other.context_ = nullptr;
    }
    return *this;
  }

  ds5_context* native() const { return context_; }

  std::vector<ds5_device_info> enumerate() const {
    uint32_t count = 0;
    ds5_result result = ds5_enumerate(context_, nullptr, 0, &count);
    if (result != DS5_OK && result != DS5_E_INSUFFICIENT_BUFFER) {
      throwIfFailed(result);
    }
    std::vector<ds5_device_info> devices(count);
    for (auto& device : devices) {
      ds5_device_info_init(&device);
    }
    throwIfFailed(ds5_enumerate(context_, devices.data(), count, &count));
    devices.resize(count);
    return devices;
  }

  std::vector<ds5_audio_endpoint> audioEndpoints() const {
    uint32_t count = 0;
    ds5_result result = ds5_audio_enumerate_endpoints(context_, nullptr, 0, &count);
    if (result != DS5_OK && result != DS5_E_INSUFFICIENT_BUFFER) {
      throwIfFailed(result);
    }
    std::vector<ds5_audio_endpoint> endpoints(count);
    for (auto& endpoint : endpoints) {
      ds5_audio_endpoint_init(&endpoint);
    }
    throwIfFailed(ds5_audio_enumerate_endpoints(context_, endpoints.data(), count, &count));
    endpoints.resize(count);
    return endpoints;
  }

  void playPcm(const std::string& endpointId, const void* pcm, uint32_t bytes, const ds5_audio_format& format) const {
    throwIfFailed(ds5_audio_play_pcm(context_, endpointId.empty() ? nullptr : endpointId.c_str(), pcm, bytes, &format));
  }

 private:
  ds5_context* context_{nullptr};
};

class AudioCapture {
 public:
  AudioCapture() = default;

  AudioCapture(ds5_device* device, ds5_audio_capture_callback callback, void* userData) {
    throwIfFailed(ds5_microphone_start(device, callback, userData, &capture_));
  }

  void check() const { throwIfFailed(ds5_audio_capture_status(capture_)); }

  AudioCapture(Context& context,
               const std::string& endpointId,
               const ds5_audio_format& format,
               ds5_audio_capture_callback callback,
               void* userData) {
    throwIfFailed(ds5_audio_capture_start(context.native(),
                                          endpointId.empty() ? nullptr : endpointId.c_str(),
                                          &format,
                                          callback,
                                          userData,
                                          &capture_));
  }

  ~AudioCapture() {
    ds5_audio_capture_stop(capture_);
  }

  AudioCapture(const AudioCapture&) = delete;
  AudioCapture& operator=(const AudioCapture&) = delete;

  AudioCapture(AudioCapture&& other) noexcept : capture_(other.capture_) {
    other.capture_ = nullptr;
  }

  AudioCapture& operator=(AudioCapture&& other) noexcept {
    if (this != &other) {
      ds5_audio_capture_stop(capture_);
      capture_ = other.capture_;
      other.capture_ = nullptr;
    }
    return *this;
  }

  ds5_audio_capture* native() const { return capture_; }

 private:
  ds5_audio_capture* capture_{nullptr};
};

// A complete output value. Building it performs no device I/O.
class Feedback {
 public:
  Feedback() { ds5_feedback_init(&frame_); }

  Feedback& lightbar(uint8_t r, uint8_t g, uint8_t b) {
    frame_.lightbar_r = r;
    frame_.lightbar_g = g;
    frame_.lightbar_b = b;
    return *this;
  }
  Feedback& rumble(uint8_t left, uint8_t right) {
    frame_.left_rumble = left;
    frame_.right_rumble = right;
    return *this;
  }
  Feedback& playerLeds(uint8_t mask) {
    frame_.player_leds = mask;
    return *this;
  }
  Feedback& micLed(ds5_mic_led mode) {
    frame_.mic_led = mode;
    return *this;
  }
  Feedback& leftTrigger(ds5_trigger_effect effect) {
    frame_.left_trigger = effect;
    return *this;
  }
  Feedback& rightTrigger(ds5_trigger_effect effect) {
    frame_.right_trigger = effect;
    return *this;
  }
  const ds5_feedback& native() const { return frame_; }

 private:
  ds5_feedback frame_;
};

class Controller {
 public:
  Controller() = default;

  Controller(ds5_context* context, const ds5_device_info& info) {
    throwIfFailed(ds5_open(context, &info, &device_));
  }

  ~Controller() { close(); }

  Controller(const Controller&) = delete;
  Controller& operator=(const Controller&) = delete;

  Controller(Controller&& other) noexcept : device_(other.device_), session_(other.session_) {
    other.device_ = nullptr;
    other.session_ = nullptr;
  }

  Controller& operator=(Controller&& other) noexcept {
    if (this != &other) {
      close();
      device_ = other.device_;
      session_ = other.session_;
      other.device_ = nullptr;
      other.session_ = nullptr;
    }
    return *this;
  }

  static Controller openFirstUsb(Context& context) {
    for (const auto& info : context.enumerate()) {
      if (info.transport == DS5_TRANSPORT_USB) {
        return Controller(context.native(), info);
      }
    }
    throw Error("No USB DualSense controller found");
  }

  static Controller watchUsb(Context& context, const ds5_device_info* selected = nullptr) {
    Controller controller;
    throwIfFailed(ds5_usb_session_create(context.native(), selected, &controller.session_));
    return controller;
  }

  ds5_state state() const {
    ds5_state state{};
    ds5_state_init(&state);
    throwIfFailed(ds5_poll_state(device_, &state));
    return state;
  }

  ds5_state state(uint32_t timeoutMs) const {
    ds5_state state{};
    ds5_state_init(&state);
    throwIfFailed(ds5_poll_state_timeout(device_, timeoutMs, &state));
    return state;
  }

  bool tryState(ds5_state& state) const {
    ds5_state_init(&state);
    ds5_result result = ds5_try_poll_state(device_, &state);
    if (result == DS5_E_TIMEOUT) {
      return false;
    }
    throwIfFailed(result);
    return true;
  }

  template <typename Callback>
  bool pollEvent(uint32_t timeoutMs, Callback&& callback) const {
    struct Pending {
      ds5_device* device;
      ds5_event event;
    } pending{};
    // Invoke application code outside the C ABI so exceptions stay in the caller.
    const auto receive = [](ds5_device* device, const ds5_event* input, void* out) {
      *static_cast<Pending*>(out) = {device, *input};
    };
    const auto result = session_ ? ds5_usb_session_poll(session_, timeoutMs, receive, &pending)
                                 : ds5_poll_event(device_, timeoutMs, receive, &pending);
    if (result == DS5_E_TIMEOUT) return false;
    throwIfFailed(result);
    if (session_) device_ = pending.device;
    callback(pending.event);
    return true;
  }

  struct Gyroscope {
    float x, y, z;
  };

  Gyroscope gyroDps(const ds5_state& state) const {
    Gyroscope rate{};
    throwIfFailed(ds5_get_gyro_dps(device_, &state, &rate.x, &rate.y, &rate.z));
    return rate;
  }

  struct Quaternion {
    float w, x, y, z;
  };

  Quaternion orientation(const ds5_state& state) const {
    Quaternion pose{};
    throwIfFailed(ds5_get_orientation(device_, &state, &pose.w, &pose.x, &pose.y, &pose.z));
    return pose;
  }

  void resetOrientation() const { ds5_reset_orientation(device_); }

  ds5_gesture gesture(const ds5_state& state) const {
    ds5_gesture event = DS5_GESTURE_NONE;
    throwIfFailed(ds5_get_gesture(device_, &state, &event));
    return event;
  }

  struct Contact {
    bool active;
    uint8_t id;
    float x, y;
  };

  static std::array<Contact, 2> touchpad(const ds5_state& state) {
    std::array<Contact, 2> contacts{};
    for (size_t index = 0; index < contacts.size(); ++index) {
      auto& finger = contacts[index];
      finger.id = state.touch[index].id;
      finger.active = ds5_touch_coordinates(&state.touch[index], &finger.x, &finger.y) != 0;
    }
    return contacts;
  }

  ds5_capabilities capabilities() const {
    ds5_capabilities capabilities{};
    ds5_capabilities_init(&capabilities);
    throwIfFailed(ds5_get_capabilities(device_, &capabilities));
    return capabilities;
  }

  bool hasCapability(ds5_capability_flags capability) const {
    return (capabilities().flags & static_cast<uint32_t>(capability)) != 0u;
  }

  class Haptics {
   public:
    explicit Haptics(ds5_device* device) : device_(device) {}
    void rumble(uint8_t left, uint8_t right) const { throwIfFailed(ds5_set_rumble(device_, left, right)); }
    void playAsync(const int16_t* stereo, uint32_t frameCount) const {
      throwIfFailed(ds5_play_haptics_pcm_async(device_, stereo, frameCount));
    }
    void stream(ds5_haptics_callback callback, void* userData = nullptr) const {
      throwIfFailed(ds5_haptics_stream_start(device_, callback, userData));
    }
    bool playing() const {
      uint32_t active = 0;
      throwIfFailed(ds5_haptics_status(device_, &active));
      return active != 0;
    }
    void stop() const { ds5_stop_haptics(device_); }
    // Blocks for duration_ms. A zero duration leaves the rumble active.
    void pattern(uint8_t left, uint8_t right, uint32_t duration_ms) const { throwIfFailed(ds5_set_haptic_pattern(device_, left, right, duration_ms)); }
   private:
    ds5_device* device_;
  };

  class Triggers {
   public:
    explicit Triggers(ds5_device* device) : device_(device) {}
    void setEffect(bool left, const ds5_trigger_effect& effect) const {
      throwIfFailed(ds5_set_trigger_effect(device_, left ? 1u : 0u, &effect));
    }
    static ds5_trigger_effect constantResistance(uint8_t start, uint8_t force) {
      ds5_trigger_effect effect{};
      ds5_trigger_effect_constant_resistance(&effect, start, force);
      return effect;
    }
    static ds5_trigger_effect sectionResistance(uint8_t start, uint8_t end, uint8_t force) {
      ds5_trigger_effect effect{};
      ds5_trigger_effect_section_resistance(&effect, start, end, force);
      return effect;
    }
    static ds5_trigger_effect weapon(uint8_t start, uint8_t end, uint8_t force) {
      ds5_trigger_effect effect{};
      ds5_trigger_effect_weapon(&effect, start, end, force);
      return effect;
    }
    static ds5_trigger_effect vibration(uint8_t start, uint8_t end, uint8_t force, uint8_t frequency) {
      ds5_trigger_effect effect{};
      ds5_trigger_effect_vibration(&effect, start, end, force, frequency);
      return effect;
    }
    void setResistance(bool left, uint8_t start, uint8_t force) const {
      setEffect(left, constantResistance(start, force));
    }
    void off(bool left) const {
      ds5_trigger_effect effect{};
      ds5_trigger_effect_off(&effect);
      setEffect(left, effect);
    }
    void off() const {
      off(true);
      off(false);
    }
   private:
    ds5_device* device_;
  };

  class Trigger {
   public:
    Trigger(ds5_device* device, bool left) : device_(device), left_(left) {}
    void resistance(float force, float start = 0.0f) const {
      Triggers(device_).setResistance(left_, unit(start), unit(force));
    }
    void section(float start, float end, float force) const {
      Triggers(device_).setEffect(left_, Triggers::sectionResistance(unit(start), unit(end), unit(force)));
    }
    void breakpoint(float start, float end, float force) const {
      Triggers(device_).setEffect(left_, Triggers::weapon(unit(start), unit(end), unit(force)));
    }
    void vibration(float force, uint8_t hz, float start = 0.0f, float end = 1.0f) const {
      Triggers(device_).setEffect(left_, Triggers::vibration(unit(start), unit(end), unit(force), hz));
    }
    void curve(const std::array<float, 10>& forces) const {
      uint8_t levels[10]{};
      for (size_t index = 0; index < forces.size(); ++index) levels[index] = unit(forces[index]);
      throwIfFailed(ds5_set_trigger_curve(device_, left_, levels, 10));
    }
    void off() const { Triggers(device_).off(left_); }

   private:
    static uint8_t unit(float value) {
      if (!(value >= 0.0f && value <= 1.0f)) throw Error("Trigger values must be in [0, 1]");
      return static_cast<uint8_t>(value * 255.0f + 0.5f);
    }
    ds5_device* device_;
    bool left_;
  };

  Trigger leftTrigger() const { return Trigger(device_, true); }
  Trigger rightTrigger() const { return Trigger(device_, false); }
  void playSpeaker(const int16_t* mono, uint32_t sampleCount) const {
    throwIfFailed(ds5_play_speaker_pcm(device_, mono, sampleCount));
  }
  void playSpeakerAsync(const int16_t* mono, uint32_t sampleCount) const {
    throwIfFailed(ds5_play_speaker_pcm_async(device_, mono, sampleCount));
  }
  bool speakerPlaying() const {
    uint32_t playing = 0;
    throwIfFailed(ds5_speaker_status(device_, &playing));
    return playing != 0;
  }
  void stopSpeaker() const { ds5_stop_speaker(device_); }
  struct Jack {
    bool headphones, microphone, micMuted;
  };
  Jack jack() const {
    uint32_t flags = 0;
    throwIfFailed(ds5_get_jack_status(device_, &flags));
    return {(flags & DS5_JACK_HEADPHONES) != 0, (flags & DS5_JACK_MICROPHONE) != 0,
            (flags & DS5_JACK_MIC_MUTED) != 0};
  }
  void playHeadphonesAsync(const int16_t* stereo, uint32_t frameCount) const {
    throwIfFailed(ds5_play_headphones_pcm_async(device_, stereo, frameCount));
  }
  AudioCapture microphone(ds5_audio_capture_callback callback, void* userData = nullptr) const {
    return AudioCapture(device_, callback, userData);
  }
  Haptics haptics() const { return Haptics(device_); }
  void rumbleAsync(uint8_t left, uint8_t right, uint32_t durationMs) const {
    throwIfFailed(ds5_rumble_async(device_, left, right, durationMs));
  }
  void playEffect(ds5_effect effect, uint8_t strength = 255) const {
    throwIfFailed(ds5_play_effect(device_, effect, strength));
  }
  void playEffect(const std::vector<ds5_rumble_keyframe>& frames) const {
    if (frames.size() > DS5_MAX_RUMBLE_KEYFRAMES) throw Error("Too many rumble keyframes");
    throwIfFailed(ds5_play_rumble_sequence(device_, frames.data(), static_cast<uint32_t>(frames.size())));
  }
  bool effectPlaying() const {
    uint32_t playing = 0;
    throwIfFailed(ds5_effect_status(device_, &playing));
    return playing != 0;
  }
  void stopEffect() const { throwIfFailed(ds5_stop_effect(device_)); }
  Triggers triggers() const { return Triggers(device_); }
  void setFeedback(const Feedback& feedback) const {
    throwIfFailed(ds5_set_feedback(device_, &feedback.native()));
  }
  void setPlayerLeds(uint8_t mask) const {
    throwIfFailed(ds5_set_player_leds(device_, mask));
  }
  void setMicLed(ds5_mic_led mode) const {
    throwIfFailed(ds5_set_mic_led(device_, mode));
  }
  void setLightbar(uint8_t r, uint8_t g, uint8_t b) const {
    throwIfFailed(ds5_set_lightbar(device_, r, g, b));
  }
  void sendRawOutputReport(const void* bytes, uint32_t size) const {
    throwIfFailed(ds5_send_raw_output_report(device_, bytes, size));
  }
  void resetFeedback() const {
    throwIfFailed(ds5_reset_feedback(device_));
  }

 private:
  void close() {
    if (session_) ds5_usb_session_destroy(session_);
    else ds5_close(device_);
  }
  mutable ds5_device* device_{nullptr};
  ds5_usb_session* session_{nullptr};
};

}  // namespace DualSense

#endif
