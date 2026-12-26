#include "regression.h"

#include <windows.h>
#include <xinput.h>
#include <dualsense/dualsense.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace regression {
namespace {
using Clock = std::chrono::steady_clock;
struct Button {
  const char* name;
  uint32_t hid;
  WORD xinput;
};
// Bits above the SDK button mask represent the four independent hat directions.
constexpr uint32_t up = 1u << 16, right = 1u << 17, down = 1u << 18, left = 1u << 19;
constexpr Button buttons[] = {
    {"a", DS5_BUTTON_CROSS, XINPUT_GAMEPAD_A},
    {"b", DS5_BUTTON_CIRCLE, XINPUT_GAMEPAD_B},
    {"x", DS5_BUTTON_SQUARE, XINPUT_GAMEPAD_X},
    {"y", DS5_BUTTON_TRIANGLE, XINPUT_GAMEPAD_Y},
    {"lb", DS5_BUTTON_L1, XINPUT_GAMEPAD_LEFT_SHOULDER},
    {"rb", DS5_BUTTON_R1, XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {"ls", DS5_BUTTON_L3, XINPUT_GAMEPAD_LEFT_THUMB},
    {"rs", DS5_BUTTON_R3, XINPUT_GAMEPAD_RIGHT_THUMB},
    {"back", DS5_BUTTON_CREATE, XINPUT_GAMEPAD_BACK},
    {"start", DS5_BUTTON_OPTIONS, XINPUT_GAMEPAD_START},
    {"up", up, XINPUT_GAMEPAD_DPAD_UP}, {"right", right, XINPUT_GAMEPAD_DPAD_RIGHT},
    {"down", down, XINPUT_GAMEPAD_DPAD_DOWN}, {"left", left, XINPUT_GAMEPAD_DPAD_LEFT},
    {"l2", DS5_BUTTON_L2, 0}, {"r2", DS5_BUTTON_R2, 0}, {"ps", DS5_BUTTON_PS, 0},
    {"touchpad", DS5_BUTTON_TOUCHPAD, 0}, {"mute", DS5_BUTTON_MUTE, 0}};
constexpr uint32_t hat[] = {up, up | right, right, right | down, down, down | left, left, left | up, 0};
constexpr const char* axes[] = {"lt", "rt", "lx", "ly", "rx", "ry"};
using Axes = std::array<int, 6>;

struct Stream {
  std::ostream& out;
  Clock::time_point start;
  const char* source;
  bool connected = false;
  bool sampled = false;
  uint32_t previous = 0;
  Axes values{};

  int64_t now() const {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
  }

  void connection(bool online) {
    if (connected == online) return;
    connected = online;
    sampled = false;
    previous = 0;
    write_event(out, {now(), source, "connected", online});
    std::cerr << source << (online ? " connected\n" : " disconnected\n");
  }

  void sample(uint32_t mask, const Axes& current) {
    const auto timestamp = now();
    for (const auto& button : buttons) {
      if ((previous ^ mask) & button.hid)
        write_event(out, {timestamp, source, button.name, (mask & button.hid) != 0});
    }
    for (size_t i = 0; i < current.size(); ++i) {
      if (!sampled || current[i] != values[i])
        write_event(out, {timestamp, source, axes[i], current[i]});
    }
    previous = mask;
    values = current;
    sampled = true;
  }
};

void on_hid(ds5_device*, const ds5_event* event, void* user) {
  auto& stream = *static_cast<Stream*>(user);
  if (event->type != DS5_EVENT_INPUT) {
    stream.connection(event->type == DS5_EVENT_CONNECTED);
    return;
  }
  const auto& state = event->state;
  stream.sample(state.buttons | hat[state.dpad],
                {state.left_trigger, state.right_trigger, state.left_stick_x, state.left_stick_y,
                 state.right_stick_x, state.right_stick_y});
}

void poll_xinput(Stream& stream, DWORD slot) {
  XINPUT_STATE state{};
  const auto result = XInputGetState(slot, &state);
  if (result != ERROR_SUCCESS && result != ERROR_DEVICE_NOT_CONNECTED)
    throw std::runtime_error("XInputGetState failed: " + std::to_string(result));
  stream.connection(result == ERROR_SUCCESS);
  if (!stream.connected) return;
  const auto& pad = state.Gamepad;
  uint32_t mask = 0;
  for (const auto& button : buttons) {
    if (pad.wButtons & button.xinput) mask |= button.hid;
  }
  stream.sample(mask, {pad.bLeftTrigger, pad.bRightTrigger, pad.sThumbLX, pad.sThumbLY,
                       pad.sThumbRX, pad.sThumbRY});
}
}  // namespace

void record(std::ostream& out, int seconds, int slot) {
  ds5_context* context = nullptr;
  if (ds5_init(&context) != DS5_OK) throw std::runtime_error(ds5_get_last_error());
  std::unique_ptr<ds5_context, decltype(&ds5_shutdown)> owner(context, ds5_shutdown);
  ds5_usb_session* session = nullptr;
  if (ds5_usb_session_create(context, nullptr, &session) != DS5_OK)
    throw std::runtime_error(ds5_get_last_error());
  std::unique_ptr<ds5_usb_session, decltype(&ds5_usb_session_destroy)> usb(session, ds5_usb_session_destroy);

  const auto start = Clock::now();
  Stream hid{out, start, "hid"};
  Stream xinput{out, start, "xinput"};
  bool saw_hid = false, saw_xinput = false;
  std::array<bool, XUSER_MAX_COUNT> alternatives{};
  auto next_scan = start;
  while (Clock::now() - start < std::chrono::seconds(seconds)) {
    if (slot < 0 && Clock::now() >= next_scan) {
      // Bind once. Rebinding after a disconnect could hide a reconnect failure.
      next_scan = Clock::now() + std::chrono::milliseconds(100);
      for (int index = 0; index < XUSER_MAX_COUNT; ++index) {
        XINPUT_STATE state{};
        const auto status = XInputGetState(index, &state);
        if (status == ERROR_DEVICE_NOT_CONNECTED) continue;
        if (status != ERROR_SUCCESS)
          throw std::runtime_error("XInputGetState failed: " + std::to_string(status));
        if (slot >= 0)
          throw std::runtime_error("Multiple XInput devices visible. Specify slot 0-3.");
        slot = index;
      }
      if (slot >= 0) std::cerr << "Auto-selected XInput slot " << slot << '\n';
    }
    if (slot >= 0) poll_xinput(xinput, slot);
    saw_xinput |= xinput.connected;
    // Probe other slots only for diagnostics. Never mix two pads in the log.
    if (slot >= 0 && !xinput.connected && Clock::now() >= next_scan) {
      next_scan = Clock::now() + std::chrono::seconds(1);
      for (int index = 0; index < XUSER_MAX_COUNT; ++index) {
        if (index == slot || alternatives[index]) continue;
        XINPUT_STATE state{};
        if (XInputGetState(index, &state) == ERROR_SUCCESS) {
          alternatives[index] = true;
          std::cerr << "XInput slot " << index << " visible while selected slot " << slot
                    << " is offline. Specify slot " << index << " to record it.\n";
        }
      }
    }
    const auto result = ds5_usb_session_poll(session, 1, on_hid, &hid);
    if (result == DS5_E_OPEN_FAILED) {
      std::cerr << ds5_get_last_error() << '\n';
    } else if (result != DS5_OK && result != DS5_E_TIMEOUT) {
      throw std::runtime_error(ds5_get_last_error());
    }
    saw_hid |= hid.sampled;
    if (!out) throw std::runtime_error("Log write failed");
  }
  if (slot < 0) {
    std::cerr << "No XInput device visible on slots 0-3. Check Steam Input visibility.\n";
  } else if (!saw_xinput) {
    std::cerr << "No XInput device visible on slot " << slot << '\n';
    if (std::none_of(alternatives.begin(), alternatives.end(), [](bool seen) { return seen; }))
      std::cerr << "No other XInput slots visible during probes. Check Steam Input visibility.\n";
  }
  if (!saw_hid) throw std::runtime_error("No USB DualSense reports received");
}
}  // namespace regression
