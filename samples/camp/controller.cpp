#include "camp.h"

#include <array>
#include <thread>
#include <vector>

namespace camp {
namespace {
using DualSense::Controller;
constexpr float tau = 6.283185307f;
constexpr float degrees = 360.0f / tau;

struct Wave {
  uint32_t index = 0;
  int action = 0;
  float pan = 0;
  float gain = 1;

  static uint32_t render(int16_t* samples, uint32_t capacity, void* user) {
    auto& wave = *static_cast<Wave*>(user);
    const bool thunder = (wave.action & 4) != 0;
    const bool release = (wave.action & 16) != 0;
    const auto length = thunder ? 40000u : release ? 30000u : 11520u;
    const auto frames = std::min(capacity, length - wave.index);
    for (uint32_t i = 0; i < frames; ++i) {
      const float time = wave.index / 48000.f;
      const float t = float(wave.index++) / length;
      const float frequency = thunder ? 58 - 16*t : release ? 60 + 40*t : (wave.action & 2) ? 128 : 86;
      const float strength = thunder ? 9800 : release ? 7900 : 6400;
      const float envelope = std::sin(tau * t * .5f) * (.73f + .27f * std::sin(tau * t * 4));
      const float value = wave.gain * strength * envelope * std::sin(tau * frequency * time);
      const float side = release ? 2*t - 1 : wave.pan;
      samples[2*i] = static_cast<int16_t>(value * (.7f - .3f * side));
      samples[2*i+1] = static_cast<int16_t>(value * (.7f + .3f * side));
    }
    return frames;
  }
};

void chime(Controller& pad, int action) {
  const bool headphones = pad.jack().headphones;
  const uint32_t frames = action & 64 ? 2400u : action & 24 ? 24000u : 5760u;
  std::vector<int16_t> pcm(frames * (headphones ? 2 : 1));
  const float base = action & 16 ? 659 : action & 8 ? 523 : action & 4 ? 126 : 294;
  for (uint32_t i = 0; i < frames; ++i) {
    const float t = float(i) / frames;
    const float phase = (action & 64 ? 890 - t * 390 : base) * tau * (i / 48000.f);
    const float tone = std::sin(phase) + .43f * std::sin(phase * 1.5f) + .24f * std::sin(phase * 2.01f);
    const auto value = static_cast<int16_t>(1250 * tone * std::min(1.f, t*35) * (1-t) * (1-t));
    if (headphones) pcm[2*i] = pcm[2*i+1] = value;
    else pcm[i] = value;
  }
  if (headphones) pad.playHeadphonesAsync(pcm.data(), frames);
  else pad.playSpeakerAsync(pcm.data(), frames);
}

class Player {
  // Callback state outlives the SDK handles that join the audio workers.
  Breath breath_;
  Wave wave_;
  Controller pad_;
  DualSense::AudioCapture capture_;
  Frame frame_;
  unsigned session_ = 0;
  ds5_dpad lastDpad_ = DS5_DPAD_NONE;
  Clock::time_point nextOutput_{}, rumbleEnd_{}, nextMotion_{}, nextPulse_{};
  bool feedback_ = false, speaker_ = false, stream_ = false, micBlocked_ = false, fallback_ = false;
  int heatBand_ = -1, rainBand_ = -1, leds_ = -1, light_ = -1, micLed_ = -1;
  int arcade_ = 0;
  Clock::time_point pulseEnd_{};

  void input(const ds5_event& event) {
    const auto& state = event.state;
    const auto fingers = pad_.touchpad(state);
    const auto& finger = fingers[0].active ? fingers[0] : fingers[1];
    frame_.pressed = event.pressed;
    frame_.dpad = state.dpad != lastDpad_ ? state.dpad : DS5_DPAD_NONE;
    lastDpad_ = state.dpad;
    frame_.gesture = event.gesture;
    frame_.battery = state.battery_percent;
    frame_.contacts = fingers[0].active + fingers[1].active;
    frame_.x = finger.x;
    frame_.y = finger.y;
    frame_.lx = (state.left_stick_x - 127.5f) / 127.5f;
    frame_.ly = (state.left_stick_y - 127.5f) / 127.5f;
    frame_.rx = (state.right_stick_x - 127.5f) / 127.5f;
    frame_.ry = (state.right_stick_y - 127.5f) / 127.5f;
    frame_.l = state.left_trigger / 255.f;
    frame_.r = state.right_trigger / 255.f;
    frame_.jack = (event.jack_flags & DS5_JACK_HEADPHONES) != 0;
    if (Clock::now() < nextMotion_) return;
    try {
      const auto q = pad_.orientation(state);
      frame_.tilt = degrees * std::atan2(2*(q.w*q.z + q.x*q.y), 1 - 2*(q.z*q.z + q.x*q.x));
      frame_.pitch = degrees * std::asin(std::clamp(2*(q.w*q.x - q.z*q.y), -1.f, 1.f));
    } catch (const DualSense::Error&) {
      frame_.fault = 4;
      nextMotion_ = Clock::now() + 2s;
    }
  }

  void poll(const ds5_event& event) {
    if (event.type == DS5_EVENT_INPUT) return input(event);
    capture_ = {};
    breath_.reset();
    frame_ = {};
    arcade_ = 0;
    pulseEnd_ = {};
    feedback_ = speaker_ = stream_ = micBlocked_ = fallback_ = false;
    heatBand_ = rainBand_ = leds_ = light_ = micLed_ = -1;
    lastDpad_ = DS5_DPAD_NONE;
    nextOutput_ = nextMotion_ = nextPulse_ = rumbleEnd_ = {};
    if (event.type == DS5_EVENT_CONNECTED) {
      frame_.session = ++session_;
      frame_.on = true;
    }
  }

  void microphone(bool enable) {
    if (!enable) {
      if (capture_.native()) capture_ = {};
      micBlocked_ = false;
      frame_.mic = false;
      frame_.level = 0;
      if (frame_.fault == 1) frame_.fault = 0;
      return;
    }
    if (micBlocked_) return;
    try {
      if (!capture_.native()) {
        breath_.reset();
        capture_ = pad_.microphone(Breath::receive, &breath_);
      }
      capture_.check();
      frame_.mic = true;
      frame_.level = breath_.level.load();
    } catch (const DualSense::Error&) {
      capture_ = {};
      micBlocked_ = true;
      frame_.mic = false;
      frame_.level = 0;
      frame_.fault = 1;
    }
  }

  void lights(const Command& cmd) {
    const int level = (cmd.heat + 3) / 4;
    const int key = 100 * (cmd.rain / 10) + level;
    if (key != light_) {
      const float wet = cmd.rain / 100.f;
      const auto r = static_cast<uint8_t>((cmd.heat ? 132 + 4*level : 10) * (1-wet));
      const auto g = static_cast<uint8_t>(22 + level*3 + 48*wet);
      const auto b = static_cast<uint8_t>((cmd.heat ? 4 : 30) + 170*wet);
      pad_.setLightbar(r, g, b);
      light_ = key;
    }
    if (cmd.stage != leds_) {
      constexpr uint8_t stages[]{0, 4, 10, 21};
      pad_.setPlayerLeds(stages[cmd.stage]);
      leds_ = cmd.stage;
    }
    if (static_cast<int>(frame_.mic) != micLed_) {
      pad_.setMicLed(frame_.mic ? DS5_MIC_LED_PULSE : DS5_MIC_LED_OFF);
      micLed_ = frame_.mic;
    }
  }

  void triggers(const Command& cmd) {
    const int heat = cmd.heat / 10;
    if (heat != heatBand_) {
      const float strength = .21f + .043f*heat;
      if (heat >= 9) pad_.rightTrigger().vibration(.38f, 22, .25f);
      else pad_.rightTrigger().curve({0,0,.14f,.2f,.25f,strength,strength,strength,.3f,.18f});
      heatBand_ = heat;
    }
    const int rain = cmd.rain / 25;
    if (rain != rainBand_) {
      pad_.leftTrigger().section(.17f, .82f, .24f + .08f*rain);
      rainBand_ = rain;
    }
  }

  void vibrations(const Command& cmd, Clock::time_point now) {
    auto haptics = pad_.haptics();
    if (rumbleEnd_ != Clock::time_point{}) {
      if (now < rumbleEnd_) return;
      haptics.rumble(0, 0);
      rumbleEnd_ = {};
    }
    if (stream_) {
      try { stream_ = haptics.playing(); }
      catch (const DualSense::Error&) { stream_ = false; fallback_ = true; frame_.fault = 3; }
    }
    int effect = cmd.actions & 55;
    float gain = 1;
    const float pressure = std::max(frame_.r, frame_.l);
    if (!effect && !stream_ && now >= nextPulse_ && pressure > .18f) {
      effect = frame_.l > frame_.r ? 2 : 1;
      gain = .25f + pressure * .95f;
    }
    if (!effect) return;
    if (stream_) haptics.stop();
    stream_ = false;
    nextPulse_ = now + std::chrono::milliseconds(500 - static_cast<int>(pressure * 220));
    if (fallback_ || (effect & 32)) {
      haptics.rumble(static_cast<uint8_t>(46 * gain), static_cast<uint8_t>(64 * gain));
      rumbleEnd_ = now + 150ms;
    } else {
      wave_ = {0, effect, cmd.wind / 100.f, gain};
      try {
        haptics.stream(Wave::render, &wave_);
        stream_ = true;
      } catch (const DualSense::Error&) {
        fallback_ = true;
        frame_.fault = 3;
      }
    }
  }

  void speaker(const Command& cmd) {
    try {
      if (speaker_ && !cmd.sound) pad_.stopSpeaker();
      if (speaker_) speaker_ = pad_.speakerPlaying();
      if (cmd.sound && !speaker_ && (cmd.actions & (cmd.arcade ? 64 : 31))) {
        chime(pad_, cmd.actions);
        speaker_ = true;
      }
    } catch (const DualSense::Error&) {
      speaker_ = false;
      frame_.fault = 2;
    }
  }

  void rest() {
    arcade_ = 0;
    nextOutput_ = nextPulse_ = pulseEnd_ = {};
    if (speaker_) pad_.stopSpeaker();
    speaker_ = false;
    if (!feedback_) return;
    pad_.resetFeedback();
    pad_.setLightbar(0, 0, 0);
    pad_.setPlayerLeds(0);
    heatBand_ = rainBand_ = leds_ = light_ = micLed_ = -1;
    feedback_ = stream_ = false;
    rumbleEnd_ = {};
  }

  void idleTrigger(int mode) {
    auto trigger = pad_.rightTrigger();
    if (mode == 1) trigger.breakpoint(.24f, .54f, .67f);
    if (mode == 2) trigger.section(.19f, .52f, .46f);
    if (mode == 3) trigger.resistance(.28f, .16f);
  }

  void arcadeFeedback(const Command& cmd, Clock::time_point now) {
    if (arcade_ != cmd.arcade) {
      if (cmd.arcade == 1) pad_.setLightbar(28, 201, 241);
      if (cmd.arcade == 2) pad_.setLightbar(174, 74, 245);
      if (cmd.arcade == 3) pad_.setLightbar(244, 69, 33);
      pad_.setPlayerLeds(cmd.arcade == 1 ? 4 : cmd.arcade == 2 ? 10 : 21);
      pad_.leftTrigger().section(.14f, .77f, .25f);
      idleTrigger(cmd.arcade);
      arcade_ = cmd.arcade;
    }
    if (cmd.actions & 64) {
      if (pulseEnd_ == Clock::time_point{} && arcade_ != 1)
        pad_.rightTrigger().vibration(arcade_ == 2 ? .52f : .38f, arcade_ == 2 ? 8 : 10, .26f);
      pulseEnd_ = now + (arcade_ == 2 ? 145ms : 115ms);
      pad_.haptics().rumble(arcade_ == 1 ? 92 : 40, arcade_ == 3 ? 65 : 103);
      rumbleEnd_ = now + (arcade_ == 1 ? 72ms : 43ms);
    }
    if (rumbleEnd_ != Clock::time_point{} && now >= rumbleEnd_) {
      pad_.haptics().rumble(0, 0);
      rumbleEnd_ = {};
    }
    if (pulseEnd_ != Clock::time_point{} && now >= pulseEnd_) {
      if (arcade_ != 1) idleTrigger(arcade_);
      pulseEnd_ = {};
    }
  }

  void update(const Command& cmd, Clock::time_point now) {
    microphone(cmd.active && cmd.mic);
    if (!cmd.active) return rest();
    if (cmd.actions & 128) pad_.resetOrientation();
    if (feedback_ && (!cmd.feedback || cmd.arcade != arcade_)) rest();
    if (cmd.feedback && cmd.arcade) {
      feedback_ = true;
      arcadeFeedback(cmd, now);
    } else if (cmd.feedback) {
      feedback_ = true;
      if (now >= nextOutput_) {
        nextOutput_ = now + 80ms;
        lights(cmd);
        triggers(cmd);
      }
      vibrations(cmd, now);
    }
    speaker(cmd);
  }

 public:
  explicit Player(DualSense::Context& context) : pad_(Controller::watchUsb(context)) {}
  void run(Link& link, const std::atomic<bool>& stop) {
    while (!stop) {
      frame_.gesture = frame_.pressed = 0;
      frame_.dpad = DS5_DPAD_NONE;
      try {
        pad_.pollEvent(16, [&](const ds5_event& event) { poll(event); });
        const auto now = Clock::now();
        const auto cmd = link.update(frame_, now);
        if (frame_.on) update(cmd, now);
      } catch (const DualSense::Error&) {
        frame_.fault = 5;
        microphone(false);
        std::this_thread::sleep_for(50ms);
      }
    }
    microphone(false);
    if (frame_.on) rest();
  }
};
}  // namespace

void runController(Link& link, const std::atomic<bool>& stop) {
  try {
    DualSense::Context context;
    Player(context).run(link, stop);
  } catch (const DualSense::Error&) {
    link.update({}, Clock::now());
  }
}
}  // namespace camp
