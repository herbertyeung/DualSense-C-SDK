#include <dualsense/dualsense.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <iostream>
#include <string>

namespace {
using Clock = std::chrono::steady_clock;
volatile std::sig_atomic_t interrupted = 0;

struct Options {
  bool once = false;
  bool effects = false;
  bool mic = false;
};

struct Demo {
  uint32_t sample = 0;
  std::atomic<uint64_t> micFrames{0};
  Clock::time_point nextDisplay{};
  bool connected = false;
  bool ready = false;
  bool feedback = false;
  bool speaker = false;
  bool streaming = false;
  bool done = false;
  DualSense::AudioCapture capture;
};

uint32_t render(int16_t* stereo, uint32_t capacity, void* user) {
  auto& sample = *static_cast<uint32_t*>(user);
  uint32_t frames = 0;
  while (frames < capacity && sample < 48000) {
    const double t = sample++ / 48000.0;
    const double wave = 8000 * std::sin(6.2831853 * 85 * t) * std::sin(3.14159265 * t);
    stereo[2 * frames] = static_cast<int16_t>(wave * (1 - t));
    stereo[2 * frames + 1] = static_cast<int16_t>(wave * t);
    ++frames;
  }
  return frames;
}

void playTone(DualSense::Controller& pad) {
  std::array<int16_t, 4800> mono{};
  std::array<int16_t, 9600> stereo{};
  for (size_t i = 0; i < mono.size(); ++i) {
    const double t = static_cast<double>(i) / mono.size();
    mono[i] = static_cast<int16_t>(1600 * std::sin(6.2831853 * 55 * t) * std::sin(3.14159265 * t));
    stereo[2 * i] = stereo[2 * i + 1] = mono[i];
  }
  if (pad.jack().headphones) pad.playHeadphonesAsync(stereo.data(), 4800);
  else pad.playSpeakerAsync(mono.data(), 4800);
}

void effects(DualSense::Controller& pad, Demo& demo, const ds5_event& event) {
  if (demo.speaker) demo.speaker = pad.speakerPlaying();
  if (demo.streaming) demo.streaming = pad.haptics().playing();
  const bool playing = pad.effectPlaying();  // Also surfaces async HID errors.
  if ((event.pressed & DS5_BUTTON_CROSS) && !demo.streaming) {
    if (playing) pad.stopEffect();
    demo.sample = 0;
    pad.haptics().stream(render, &demo.sample);
    demo.streaming = true;
  }
  if (!demo.streaming) {
    if (event.pressed & DS5_BUTTON_CIRCLE) pad.stopEffect();
    else if (event.pressed & DS5_BUTTON_R2) pad.playEffect(DS5_EFFECT_PISTOL, 180);
    else if (event.pressed & DS5_BUTTON_L1) pad.playEffect(DS5_EFFECT_RELOAD, 180);
  }
  if ((event.pressed & DS5_BUTTON_SQUARE) && !demo.speaker) {
    playTone(pad);
    demo.speaker = true;
  }
  if (event.pressed & DS5_BUTTON_R1) {
    demo.feedback = true;
    pad.setLightbar(0, 48, 120);
    pad.setPlayerLeds(4);
    pad.leftTrigger().resistance(0.35f, 0.2f);
    pad.rightTrigger().section(0.3f, 0.75f, 0.45f);
  }
  if (event.released & DS5_BUTTON_R1) {
    pad.triggers().off();
    pad.setPlayerLeds(0);
    pad.setLightbar(0, 0, 0);
    demo.feedback = false;
  }
}

void microphone(DualSense::Controller& pad, Demo& demo, const ds5_event& event) {
  if (event.pressed & DS5_BUTTON_CREATE) {
    demo.micFrames = 0;
    demo.capture = pad.microphone([](const void*, uint32_t bytes, const ds5_audio_format*, void* user) {
      *static_cast<std::atomic<uint64_t>*>(user) += bytes / sizeof(int16_t);
    }, &demo.micFrames);
    std::cout << "Microphone active. Release Create to stop.\n";
  }
  if (!demo.capture.native()) return;
  demo.capture.check();
  if (event.released & DS5_BUTTON_CREATE) {
    demo.capture = {};
    std::cout << "Microphone stopped. Frames received " << demo.micFrames.load() << '\n';
  }
}

void display(DualSense::Controller& pad, Demo& demo, const ds5_event& event) {
  const auto& state = event.state;
  if (event.pressed & DS5_BUTTON_TRIANGLE) pad.resetOrientation();
  const auto pose = pad.orientation(state);
  if (event.gesture != DS5_GESTURE_NONE) {
    constexpr const char* gestures[]{"none", "tap", "hold", "left", "right", "up", "down"};
    std::cout << "Gesture " << gestures[event.gesture] << '\n';
  }
  if (Clock::now() < demo.nextDisplay && !event.pressed && !event.released) return;
  demo.nextDisplay = Clock::now() + std::chrono::seconds(1);
  const auto gyro = pad.gyroDps(state);
  const auto touches = pad.touchpad(state);
  std::cout << "Buttons +" << event.pressed << " -" << event.released
            << "  L2/R2 " << int(state.left_trigger) << '/' << int(state.right_trigger)
            << "  gyro " << gyro.x << ' ' << gyro.y << ' ' << gyro.z
            << "  pose " << pose.w << ' ' << pose.x << ' ' << pose.y << ' ' << pose.z
            << "  contacts " << (touches[0].active + touches[1].active)
            << "  headphones " << pad.jack().headphones << "  battery " << int(state.battery_percent) << "%\n";
}

void handle(DualSense::Controller& pad, Demo& demo, const Options& options, const ds5_event& event) {
  if (event.type == DS5_EVENT_DISCONNECTED) {
    demo.capture = {};
    demo.connected = demo.ready = demo.feedback = demo.speaker = demo.streaming = false;
    std::cout << "Disconnected. Waiting for the same controller.\n";
    return;
  }
  if (event.type == DS5_EVENT_CONNECTED) {
    demo.connected = true;
    demo.nextDisplay = {};
    std::cout << "USB connected.\n";
    return;
  }
  display(pad, demo, event);
  demo.done = options.once || (event.pressed & DS5_BUTTON_OPTIONS);
  // A button held across reconnect must not restart capture or feedback.
  if (demo.done || !demo.ready) {
    demo.ready = event.state.buttons == 0;
    return;
  }
  if (options.effects) effects(pad, demo, event);
  if (options.mic) microphone(pad, demo, event);
}

int run(const Options& options) {
  DualSense::Context context;
  Demo demo;
  auto pad = DualSense::Controller::watchUsb(context);
  const auto deadline = Clock::now() + std::chrono::seconds(5);
  int result = 0;
  try {
    while (!interrupted && !demo.done) {
      pad.pollEvent(30, [&](const ds5_event& event) { handle(pad, demo, options, event); });
      if (options.once && !demo.done && Clock::now() >= deadline) {
        std::cerr << "No USB input within five seconds. Check the cable.\n";
        result = 2;
        break;
      }
    }
  } catch (const DualSense::Error& error) {
    std::cerr << error.what() << '\n';
    result = 1;
  }
  demo.capture = {};
  if (demo.connected && demo.feedback) {
    pad.triggers().off();
    pad.setPlayerLeds(0);
    pad.setLightbar(0, 0, 0);
  }
  return result;
}
}  // namespace

int main(int argc, char** argv) try {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string flag = argv[i];
    if (flag == "--once") options.once = true;
    else if (flag == "--effects") options.effects = true;
    else if (flag == "--mic") options.mic = true;
    else {
      std::cerr << "Usage: usb_events [--once] [--effects] [--mic]\n";
      return 2;
    }
  }
  std::signal(SIGINT, [](int) { interrupted = 1; });
  std::cout << "Waiting for USB. Triangle resets pose. Options or Ctrl+C exits.\n";
  if (options.effects) {
    std::cout << "R2 pistol, L1 reload, Circle stops rumble. Hold R1 for lights and triggers.\n"
              << "Cross streams haptics. Square plays a tone.\n";
  }
  if (options.mic) std::cout << "Hold Create to count microphone frames. No audio is saved.\n";
  return run(options);
} catch (const DualSense::Error& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
