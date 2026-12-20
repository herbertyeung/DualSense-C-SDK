#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <dualsense/dualsense.h>
#include <dualsense/dualsense.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "core.h"
#include "output_report.h"
#include "report_parser.h"
#include "../tools/ship_controls.h"
#include "../tools/ship_feedback.h"
#include "../tools/ship_systems.h"
#include "../tools/wav_pcm.h"

namespace {

class TestFailure : public std::runtime_error {
 public:
  explicit TestFailure(const std::string& message) : std::runtime_error(message) {}
};

const char* g_current_test = "<none>";

void expect(bool condition, const char* expression, const char* file, int line) {
  if (condition) {
    return;
  }

  std::string message = "FAILED ";
  message += g_current_test;
  message += ": ";
  message += expression;
  message += " at ";
  message += file;
  message += ":";
  message += std::to_string(line);
  throw TestFailure(message);
}

void run_test(const char* name, void (*test)()) {
  g_current_test = name;
  test();
  std::cout << "PASS " << name << "\n";
}

}  // namespace

#define assert(expression) expect((expression), #expression, __FILE__, __LINE__)

static void test_abi_structs_are_versioned() {
  ds5_device_info info{};
  ds5_device_info_init(&info);
  assert(info.size == sizeof(ds5_device_info));
  assert(info.version == 1u);
  assert(info.capabilities.size == sizeof(ds5_capabilities));
  assert(info.capabilities.version == 1u);

  ds5_state state{};
  ds5_state_init(&state);
  assert(state.size == sizeof(ds5_state));
  assert(state.version == 1u);
  assert(state.dpad == DS5_DPAD_NONE);
  assert(state.raw_report_size == 0u);
}

static void test_public_helpers_report_version_and_results() {
  uint32_t major = 99;
  uint32_t minor = 99;
  uint32_t patch = 99;
  ds5_get_version(&major, &minor, &patch);
  assert(major == DS5_VERSION_MAJOR);
  assert(minor == DS5_VERSION_MINOR);
  assert(patch == DS5_VERSION_PATCH);
  assert(std::strcmp(ds5_get_version_string(), DS5_VERSION_STRING) == 0);
  assert(std::strcmp(ds5_result_to_string(DS5_OK), "DS5_OK") == 0);
  assert(std::strcmp(ds5_result_to_string(DS5_E_TIMEOUT), "DS5_E_TIMEOUT") == 0);
  assert(std::strcmp(ds5_result_to_string(static_cast<ds5_result>(-999)), "DS5_E_UNKNOWN") == 0);
}

static void test_public_trigger_builders() {
  ds5_trigger_effect effect{};
  ds5_trigger_effect_constant_resistance(&effect, 12, 180);
  assert(effect.mode == DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE);
  assert(effect.start_position == 12);
  assert(effect.force == 180);

  ds5_trigger_effect_section_resistance(&effect, 4, 18, 160);
  assert(effect.mode == DS5_TRIGGER_EFFECT_SECTION_RESISTANCE);
  assert(effect.start_position == 4);
  assert(effect.end_position == 18);
  assert(effect.force == 160);

  ds5_trigger_effect_weapon(&effect, 3, 9, 220);
  assert(effect.mode == DS5_TRIGGER_EFFECT_WEAPON);
  assert(effect.end_position == 9);

  ds5_trigger_effect_vibration(&effect, 2, 20, 200, 33);
  assert(effect.mode == DS5_TRIGGER_EFFECT_VIBRATION);
  assert(effect.frequency == 33);

  ds5_trigger_effect_off(&effect);
  assert(effect.mode == DS5_TRIGGER_EFFECT_OFF);
  assert(effect.force == 0);
}

static void test_public_struct_version_is_enforced() {
  ds5_context context{};
  ds5_device device{};
  device.context = &context;
  device.info.capabilities = ds5_internal_capabilities_for_transport(DS5_TRANSPORT_USB);

  ds5_capabilities caps{};
  ds5_capabilities_init(&caps);
  caps.version = DS5_STRUCT_VERSION + 1u;
  assert(ds5_get_capabilities(&device, &caps) == DS5_E_INVALID_ARGUMENT);
}

static void test_poll_timeout_validates_arguments() {
  ds5_state state{};
  ds5_state_init(&state);
  assert(ds5_poll_state_timeout(nullptr, 0, &state) == DS5_E_INVALID_ARGUMENT);

  ds5_context context{};
  ds5_device device{};
  device.context = &context;
  state.version = DS5_STRUCT_VERSION + 1u;
  assert(ds5_try_poll_state(&device, &state) == DS5_E_INVALID_ARGUMENT);
}

static void test_reset_feedback_clears_cached_output_before_transport_check() {
  ds5_context context{};
  ds5_device device{};
  device.context = &context;
  device.info.transport = DS5_TRANSPORT_BLUETOOTH;
  device.output.left_rumble = 20;
  device.output.right_rumble = 30;
  device.output.mic_led = DS5_MIC_LED_ON;
  ds5_trigger_effect_constant_resistance(&device.output.left_trigger, 12, 100);
  ds5_trigger_effect_vibration(&device.output.right_trigger, 4, 20, 180, 30);

  assert(ds5_reset_feedback(&device) == DS5_E_UNSUPPORTED_TRANSPORT);
  assert(device.output.left_rumble == 0);
  assert(device.output.right_rumble == 0);
  assert(device.output.mic_led == DS5_MIC_LED_OFF);
  assert(device.output.left_trigger.mode == DS5_TRIGGER_EFFECT_OFF);
  assert(device.output.right_trigger.mode == DS5_TRIGGER_EFFECT_OFF);
}

static void test_reset_feedback_rejects_null_device() {
  assert(ds5_reset_feedback(nullptr) == DS5_E_INVALID_ARGUMENT);
}

static void test_reset_feedback_output_encoding_is_clear() {
  ds5_output_state output{};
  output.left_rumble = 99;
  output.right_rumble = 88;
  output.mic_led = DS5_MIC_LED_ON;
  ds5_trigger_effect_constant_resistance(&output.left_trigger, 12, 100);
  ds5_trigger_effect_vibration(&output.right_trigger, 4, 20, 180, 30);

  output.left_rumble = 0;
  output.right_rumble = 0;
  output.mic_led = DS5_MIC_LED_OFF;
  ds5_trigger_effect_off(&output.left_trigger);
  ds5_trigger_effect_off(&output.right_trigger);

  ds5_internal_output_report report = ds5_internal_build_usb_output_report(&output);
  assert(report.bytes[1] == 0x0f);
  assert(report.bytes[3] == 0);
  assert(report.bytes[4] == 0);
  assert(report.bytes[9] == DS5_MIC_LED_OFF);
  assert(report.bytes[11] == 0x05);
  assert(report.bytes[22] == 0x05);
}

static void test_capabilities_for_usb_are_full_featured() {
  ds5_capabilities caps = ds5_internal_capabilities_for_transport(DS5_TRANSPORT_USB);
  assert((caps.flags & DS5_CAP_TOUCHPAD) != 0u);
  assert((caps.flags & DS5_CAP_IMU) != 0u);
  assert((caps.flags & DS5_CAP_HAPTICS) != 0u);
  assert((caps.flags & DS5_CAP_ADAPTIVE_TRIGGERS) != 0u);
  assert((caps.flags & DS5_CAP_AUDIO_SPEAKER) != 0u);
  assert((caps.flags & DS5_CAP_AUDIO_MICROPHONE) != 0u);
}

static void test_capabilities_for_bluetooth_are_reduced() {
  ds5_capabilities caps = ds5_internal_capabilities_for_transport(DS5_TRANSPORT_BLUETOOTH);
  assert((caps.flags & DS5_CAP_HAPTICS) == 0u);
  assert((caps.flags & DS5_CAP_ADAPTIVE_TRIGGERS) == 0u);
  assert((caps.flags & DS5_CAP_LIGHTBAR) == 0u);
  assert((caps.flags & DS5_CAP_INPUT) != 0u);
  assert((caps.flags & DS5_CAP_RAW_REPORTS) != 0u);
  assert((caps.flags & (DS5_CAP_TOUCHPAD | DS5_CAP_IMU)) == 0u);
  assert(ds5_internal_capabilities_for_transport(DS5_TRANSPORT_UNKNOWN).flags == 0u);
}

static void test_usb_input_report_parser() {
  // Synthetic USB frame based on Linux hid-playstation.c dualsense_input_report.
  // The timestamp and fourth button byte must not affect contacts or charge.
  const uint8_t report[] = {
      0x01, 0x80, 0x81, 0x82, 0x83, 0x19, 0xe6, 0x00, 0x30, 0x24, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00,
      0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x78, 0x56, 0x34, 0x12,
      0x00, 0x80, 0x00, 0x00, 0x00, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

  ds5_state state{};
  ds5_result result = ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state);
  assert(result == DS5_OK);
  assert(state.left_stick_x == 128);
  assert(state.right_stick_y == 131);
  assert(state.left_trigger == 25);
  assert(state.right_trigger == 230);
  assert((state.buttons & DS5_BUTTON_CROSS) != 0u);
  assert((state.buttons & DS5_BUTTON_SQUARE) != 0u);
  assert(state.battery_percent == 100);
  assert(!state.touch[0].active && !state.touch[1].active);
  assert(state.gyro_x == 0x0201);
  assert(state.gyro_y == 0x0403);
  assert(state.gyro_z == 0x0605);
  assert(state.accel_x == 0x0807);
  assert(state.accel_y == 0x0a09);
  assert(state.accel_z == 0x0c0b);
  assert(state.raw_report_size == sizeof(report));
  assert(std::memcmp(state.raw_report, report, sizeof(report)) == 0);
}

static void test_usb_battery_status() {
  uint8_t report[64]{0x01};
  const struct { uint8_t status; uint8_t percent; } cases[] = {
      {0x00, 5}, {0x08, 85}, {0x0a, 100}, {0x13, 35}, {0x1a, 100},
      {0x20, 100}, {0xa3, 0}, {0xb3, 0}, {0xf3, 0}, {0x34, 0}};
  ds5_state state{};
  for (const auto& sample : cases) {
    report[53] = sample.status;
    assert(ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state) == DS5_OK);
    assert(state.battery_percent == sample.percent);
  }
  for (uint8_t band = 11; band <= 15; ++band) {
    for (uint8_t charging = 0; charging <= 2; ++charging) {
      report[53] = static_cast<uint8_t>((charging << 4) | band);
      assert(ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state) == DS5_OK);
      assert(state.battery_percent == 0);
    }
  }
}

static void test_usb_poll_reads_one_queued_report_at_a_time() {
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device(), ds5_close);
  device->info.transport = DS5_TRANSPORT_USB;
  device->input_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  assert(device->input_event != nullptr);
  HANDLE writer = nullptr;
  assert(CreatePipe(&device->handle, &writer, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> sender(writer, CloseHandle);
  uint8_t queued[128]{};
  queued[0] = queued[64] = 1;
  queued[7] = 41;
  queued[54] = 0xff;
  queued[71] = 42;
  DWORD written = 0;
  assert(WriteFile(sender.get(), queued, sizeof(queued), &written, nullptr) && written == sizeof(queued));
  sender.reset();
  ds5_state state{};
  ds5_state_init(&state);
  assert(ds5_try_poll_state(device.get(), &state) == DS5_OK);
  assert(state.raw_report_size == 64 && state.raw_report[7] == 41);
  uint32_t flags = 0;
  assert(ds5_get_jack_status(device.get(), &flags) == DS5_OK && flags == 7);
  assert(ds5_try_poll_state(device.get(), &state) == DS5_OK);
  assert(state.raw_report_size == 64 && state.raw_report[7] == 42);
  assert(ds5_get_jack_status(device.get(), &flags) == DS5_OK && flags == 0);
}

static void test_usb_event_dispatch() {
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device(), ds5_close);
  auto collect = [](ds5_device*, const ds5_event* event, void* user) {
    static_cast<std::vector<ds5_event>*>(user)->push_back(*event);
  };
  std::vector<ds5_event> events;
  assert(ds5_poll_event(nullptr, 0, collect, &events) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_poll_event(device.get(), 0, collect, &events) == DS5_E_UNSUPPORTED_TRANSPORT);
  device->info.transport = DS5_TRANSPORT_USB;
  assert(ds5_poll_event(device.get(), 0, nullptr, &events) == DS5_E_INVALID_ARGUMENT);
  device->input_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE writer = nullptr;
  assert(CreatePipe(&device->handle, &writer, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> sender(writer, CloseHandle);
  auto send = [&](uint8_t buttons, uint8_t contact, uint32_t ticks) {
    uint8_t report[64]{1};
    report[8] = buttons | DS5_DPAD_NONE;
    report[33] = contact;
    report[37] = 0x80;
    report[54] = 0xf9;
    std::memcpy(report + 28, &ticks, sizeof(ticks));
    DWORD written = 0;
    assert(WriteFile(sender.get(), report, sizeof(report), &written, nullptr));
    assert(ds5_poll_event(device.get(), 0, collect, &events) == DS5_OK);
  };
  send(0x20, 1, 0);
  send(0x20, 1, 12000);
  send(0x40, 0x81, 24000);
  sender.reset();
  assert(ds5_poll_event(device.get(), 0, collect, &events) == DS5_E_IO);
  assert(events.size() == 3 && events[0].type == DS5_EVENT_INPUT);
  assert(events[0].size == sizeof(ds5_event) && events[0].version == DS5_STRUCT_VERSION);
  assert(events[0].pressed == DS5_BUTTON_CROSS && !events[0].released);
  assert(!events[1].pressed && !events[1].released && events[1].state.buttons == DS5_BUTTON_CROSS);
  assert(events[2].released == DS5_BUTTON_CROSS && events[2].pressed == DS5_BUTTON_CIRCLE);
  assert(events[2].gesture == DS5_GESTURE_TAP && events[2].jack_flags == DS5_JACK_HEADPHONES);
}

static void test_usb_session_selection() {
  ds5_device_info selected{}, candidate{};
  ds5_device_info_init(&candidate);
  candidate.transport = DS5_TRANSPORT_USB;
  candidate.vendor_id = 0x054c;
  candidate.product_id = 0x0ce6;
  candidate.path[0] = 'A';
  assert(ds5_matches_usb(selected, candidate));
  selected = candidate;
  candidate.path[0] = 'B';
  assert(!ds5_matches_usb(selected, candidate));
  candidate.serial[0] = selected.serial[0] = 'X';
  assert(ds5_matches_usb(selected, candidate));
  candidate.serial[0] = 'Y';
  assert(!ds5_matches_usb(selected, candidate));
  candidate = selected;
  candidate.product_id = 0x0df2;
  assert(!ds5_matches_usb(selected, candidate));
  candidate.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(!ds5_matches_usb({}, candidate));
  ds5_context context{};
  ds5_usb_session* session = nullptr;
  assert(ds5_usb_session_create(nullptr, nullptr, &session) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_usb_session_create(&context, &candidate, &session) == DS5_E_UNSUPPORTED_TRANSPORT);
  assert(ds5_usb_session_create(&context, &selected, &session) == DS5_OK);
  session->next_scan = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  auto unexpected = [](ds5_device*, const ds5_event*, void*) { assert(false); };
  assert(ds5_usb_session_poll(session, 0, unexpected, nullptr) == DS5_E_TIMEOUT);
  assert(ds5_usb_session_poll(session, 0, nullptr, nullptr) == DS5_E_INVALID_ARGUMENT);
  ds5_usb_session_destroy(session);
  ds5_usb_session_destroy(nullptr);
}

static void test_usb_discovery_open_race() {
  ds5_usb_session session{};
  ds5_device_info candidates[2]{};
  for (auto& info : candidates) {
    ds5_device_info_init(&info);
    info.transport = DS5_TRANSPORT_USB;
  }
  candidates[0].path[0] = 'A';
  candidates[1].path[0] = 'B';
  const auto open = [](ds5_context*, const ds5_device_info* candidate, ds5_device** output) {
    if (candidate->path[0] == 'A') return DS5_E_OPEN_FAILED;
    *output = new ds5_device();
    (*output)->info = *candidate;
    return DS5_OK;
  };

  assert(ds5_open_usb_candidates(session, candidates, 1, open) == DS5_E_TIMEOUT);
  assert(!session.device && !session.selected.path[0]);
  assert(ds5_open_usb_candidates(session, candidates, 2, open) == DS5_OK);
  assert(session.device && session.device->info.path[0] == 'B' && session.selected.path[0] == 'B');
  ds5_close(session.device);
  session.device = nullptr;

  session.selected = candidates[0];
  assert(ds5_open_usb_candidates(session, candidates, 2, open) == DS5_E_OPEN_FAILED);
  assert(!session.device && session.selected.path[0] == 'A');
}

static void test_usb_session_disconnect() {
  ds5_context context{};
  ds5_usb_session* session = nullptr;
  assert(ds5_usb_session_create(&context, nullptr, &session) == DS5_OK);
  std::unique_ptr<ds5_usb_session, decltype(&ds5_usb_session_destroy)> owner(session, ds5_usb_session_destroy);
  auto device = session->device = new ds5_device();
  device->info.transport = DS5_TRANSPORT_USB;
  device->input_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE writer = nullptr;
  assert(CreatePipe(&device->handle, &writer, nullptr, 0));
  uint8_t invalid[64]{};
  DWORD written = 0;
  assert(WriteFile(writer, invalid, sizeof(invalid), &written, nullptr));
  CloseHandle(writer);
  int calls = 0;
  auto callback = [](ds5_device* current, const ds5_event* event, void* user) {
    assert(!current && event->type == DS5_EVENT_DISCONNECTED);
    ++*static_cast<int*>(user);
  };
  assert(ds5_usb_session_poll(session, 0, callback, &calls) == DS5_E_IO && calls == 0);
  assert(session->device == device);
  assert(ds5_usb_session_poll(session, 0, callback, &calls) == DS5_OK);
  assert(calls == 1 && !session->device);
  assert(ds5_usb_session_poll(session, 0, callback, &calls) == DS5_E_TIMEOUT && calls == 1);
}

static void test_bluetooth_short_input_report_parser() {
  unsigned char report[10]{};
  report[0] = 0x01;
  report[1] = 127;
  report[2] = 128;
  report[3] = 129;
  report[4] = 130;
  report[5] = 0x24;
  report[6] = 0x82;
  report[7] = 0x03;
  report[8] = 44;
  report[9] = 210;

  ds5_state state{};
  ds5_result result = ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_BLUETOOTH, &state);
  assert(result == DS5_OK);
  assert(state.left_stick_x == 127);
  assert(state.left_stick_y == 128);
  assert(state.right_stick_x == 129);
  assert(state.right_stick_y == 130);
  assert(state.left_trigger == 44);
  assert(state.right_trigger == 210);
  assert(state.dpad == DS5_DPAD_DOWN);
  assert((state.buttons & DS5_BUTTON_CROSS) != 0u);
  assert((state.buttons & DS5_BUTTON_R1) != 0u);
  assert((state.buttons & DS5_BUTTON_R3) != 0u);
  assert((state.buttons & DS5_BUTTON_PS) != 0u);
  assert((state.buttons & DS5_BUTTON_TOUCHPAD) != 0u);
  assert(state.transport == DS5_TRANSPORT_BLUETOOTH);
  assert(state.raw_report_size == sizeof(report));

  // Windows may deliver the simple report in a maximum-sized HID buffer.
  uint8_t padded[78];
  std::memset(padded, 0x55, sizeof(padded));
  std::memcpy(padded, report, sizeof(report));
  padded[7] |= 0x04;
  ds5_state simple{};
  assert(ds5_internal_parse_input_report(padded, sizeof(padded), DS5_TRANSPORT_BLUETOOTH, &simple) == DS5_OK);
  assert(simple.buttons == state.buttons && simple.dpad == state.dpad);
  assert(simple.left_trigger == 44 && simple.right_trigger == 210);
  assert(!simple.touch[0].active && !simple.touch[1].active);
  assert(simple.gyro_x == 0 && simple.accel_z == 0 && simple.battery_percent == 0);
  assert(simple.raw_report_size == sizeof(padded));
  assert(std::memcmp(simple.raw_report, padded, sizeof(padded)) == 0);
}

// Fixed independent checksum from zlib.crc32(b'\xa1' + frame[:74]), little-endian.
static constexpr uint8_t kBluetoothFrame[] = {
    0x31, 0x01, 0x7f, 0x80, 0x81, 0x82, 0x2c, 0xd2, 0x06, 0x24, 0x82, 0x07, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xfe, 0xff, 0xff, 0x7f, 0x00, 0x80, 0x2c, 0x00, 0xa0,
    0xff, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x34, 0x12, 0x36, 0x86,
    0xbc, 0x45, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xd3, 0x66, 0x5e, 0x5f};

static void test_bluetooth_extended_input_report_parser() {
  ds5_state state{};
  assert(ds5_internal_parse_input_report(kBluetoothFrame, sizeof(kBluetoothFrame),
                                         DS5_TRANSPORT_BLUETOOTH, &state) == DS5_OK);
  assert(state.left_stick_x == 127 && state.left_stick_y == 128);
  assert(state.right_stick_x == 129 && state.right_stick_y == 130);
  assert(state.left_trigger == 44 && state.right_trigger == 210);
  assert(state.dpad == DS5_DPAD_DOWN);
  assert(state.buttons == (DS5_BUTTON_CROSS | DS5_BUTTON_R1 | DS5_BUTTON_R3 |
                           DS5_BUTTON_PS | DS5_BUTTON_TOUCHPAD | DS5_BUTTON_MUTE));
  assert(state.gyro_x == -2 && state.gyro_y == 32767 && state.gyro_z == -32768);
  assert(state.accel_x == 44 && state.accel_y == -96 && state.accel_z == 1024);
  assert(state.touch[0].active && state.touch[0].x == 0x234 && state.touch[0].y == 0x361);
  assert(!state.touch[1].active && state.touch[1].id == 6);
  assert(state.battery_percent == 65);
  assert(state.transport == DS5_TRANSPORT_BLUETOOTH);
  assert(state.raw_report_size == sizeof(kBluetoothFrame));
  assert(std::memcmp(state.raw_report, kBluetoothFrame, sizeof(kBluetoothFrame)) == 0);
}

static void test_invalid_input_frames_preserve_state() {
  uint8_t report[79]{0x01};
  ds5_state state{};
  state.buttons = DS5_BUTTON_CROSS;
  const auto reject = [&](ds5_transport transport, size_t length) {
    assert(ds5_internal_parse_input_report(report, length, transport, &state) != DS5_OK);
    assert(state.buttons == DS5_BUTTON_CROSS);
  };
  assert(ds5_internal_parse_input_report(nullptr, 64, DS5_TRANSPORT_USB, &state) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_internal_parse_input_report(report, 64, DS5_TRANSPORT_USB, nullptr) == DS5_E_INVALID_ARGUMENT);
  reject(DS5_TRANSPORT_UNKNOWN, 64);
  for (size_t length = 0; length <= sizeof(report); ++length) {
    if (length != 64) reject(DS5_TRANSPORT_USB, length);
    if (length != 10 && length != 78) reject(DS5_TRANSPORT_BLUETOOTH, length);
  }
  report[0] = 0x7f;
  reject(DS5_TRANSPORT_USB, 64);
  reject(DS5_TRANSPORT_BLUETOOTH, 78);
  std::memcpy(report, kBluetoothFrame, sizeof(kBluetoothFrame));
  reject(DS5_TRANSPORT_USB, 64);
  reject(DS5_TRANSPORT_BLUETOOTH, 77);
  reject(DS5_TRANSPORT_BLUETOOTH, 79);
  for (size_t index = 1; index < sizeof(kBluetoothFrame); ++index) {
    report[index] ^= 1u;
    reject(DS5_TRANSPORT_BLUETOOTH, 78);
    report[index] ^= 1u;
  }
}

static void test_bluetooth_capabilities_follow_valid_input() {
  // Preload one packet at a time so the public polling path can run without hardware.
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device(), ds5_close);
  device->info.transport = DS5_TRANSPORT_BLUETOOTH;
  device->info.capabilities = ds5_internal_capabilities_for_transport(device->info.transport);
  device->input_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  assert(device->input_event != nullptr);
  HANDLE writer = nullptr;
  assert(CreatePipe(&device->handle, &writer, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> sender(writer, CloseHandle);
  ds5_state state{};
  ds5_state_init(&state);
  const auto poll = [&](const uint8_t* packet, DWORD size) {
    DWORD written = 0;
    assert(WriteFile(sender.get(), packet, size, &written, nullptr) && written == size);
    return ds5_try_poll_state(device.get(), &state);
  };
  const auto flags = [&]() {
    ds5_capabilities caps{};
    ds5_capabilities_init(&caps);
    assert(ds5_get_capabilities(device.get(), &caps) == DS5_OK);
    return caps.flags;
  };
  const uint32_t basic = DS5_CAP_INPUT | DS5_CAP_RAW_REPORTS;
  const uint32_t extended = basic | DS5_CAP_TOUCHPAD | DS5_CAP_IMU;
  assert(flags() == basic);
  uint8_t corrupt[78]{0x31};
  assert(poll(corrupt, sizeof(corrupt)) == DS5_E_IO);
  assert(std::strstr(ds5_get_last_error(), "CRC") != nullptr);
  assert(flags() == basic);
  assert(poll(kBluetoothFrame, sizeof(kBluetoothFrame)) == DS5_OK);
  assert(flags() == extended && state.touch[0].active);
  const uint8_t simple[10]{0x01};
  assert(poll(simple, sizeof(simple) - 1) == DS5_E_IO);
  assert(flags() == extended && state.touch[0].active);
  assert(poll(simple, sizeof(simple)) == DS5_OK);
  assert(flags() == basic && !state.touch[0].active && state.gyro_x == 0);
}

static void test_bluetooth_output_reports_are_rejected_before_io() {
  ds5_context context{};
  ds5_device device{};
  device.context = &context;
  device.info.transport = DS5_TRANSPORT_BLUETOOTH;
  device.handle = INVALID_HANDLE_VALUE;

  ds5_result result = ds5_set_rumble(&device, 10, 20);
  assert(result == DS5_E_UNSUPPORTED_TRANSPORT);
}

static void test_output_report_builder_light_rumble_trigger() {
  ds5_output_state output{};
  output.lightbar_r = 10;
  output.lightbar_g = 20;
  output.lightbar_b = 30;
  output.player_leds = 0x15;
  output.mic_led = DS5_MIC_LED_ON;
  output.left_rumble = 64;
  output.right_rumble = 192;
  output.left_trigger.mode = DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE;
  output.left_trigger.start_position = 12;
  output.left_trigger.force = 200;

  ds5_internal_output_report report = ds5_internal_build_usb_output_report(&output);
  assert(report.size == 48u);
  assert(report.bytes[0] == 0x02);
  assert(report.bytes[1] == 0x0f);
  assert(report.bytes[2] == 0x15);
  assert(report.bytes[3] == 192);
  assert(report.bytes[4] == 64);
  assert(report.bytes[9] == DS5_MIC_LED_ON);
  assert(report.bytes[22] == DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE);
  assert(report.bytes[23] == 12);
  assert(report.bytes[24] == 200);
  assert(report.bytes[44] == 0x15);
  assert(report.bytes[45] == 10);
  assert(report.bytes[46] == 20);
  assert(report.bytes[47] == 30);
  // Even a stale cached motor value cannot select classic mode during waveform playback.
  for (auto update : {ds5_output_update::all, ds5_output_update::non_trigger, ds5_output_update::rumble,
                      ds5_output_update::left_trigger, ds5_output_update::right_trigger}) {
    report = ds5_internal_build_usb_output_report(&output, update, nullptr, true);
    assert((report.bytes[1] & 3) == 0 && report.bytes[3] == 0 && report.bytes[4] == 0);
  }
}

static void test_output_report_builder_encodes_all_public_trigger_modes() {
  ds5_output_state output{};
  output.right_trigger.mode = DS5_TRIGGER_EFFECT_SECTION_RESISTANCE;
  output.right_trigger.start_position = 8;
  output.right_trigger.end_position = 22;
  output.right_trigger.force = 140;
  output.left_trigger.mode = DS5_TRIGGER_EFFECT_WEAPON;
  output.left_trigger.start_position = 80;
  output.left_trigger.end_position = 180;
  output.left_trigger.force = 220;

  ds5_internal_output_report report = ds5_internal_build_usb_output_report(&output);
  const uint8_t section[11]{0x02, 8, 22, 140};
  const uint8_t breakpoint[11]{0x25, 0x88, 0, 6};
  assert(std::memcmp(report.bytes + 11, section, sizeof(section)) == 0);
  assert(std::memcmp(report.bytes + 22, breakpoint, sizeof(breakpoint)) == 0);

  ds5_trigger_effect_vibration(&output.right_trigger, 205, 255, 255, 33);
  report = ds5_internal_build_usb_output_report(&output);
  const uint8_t vibration[11]{0x26, 0, 3, 0, 0, 0, 0x3f, 0, 0, 33, 0};
  assert(std::memcmp(report.bytes + 11, vibration, sizeof(vibration)) == 0);
  ds5_trigger_effect_vibration(&output.right_trigger, 0, 255, 255, 0);
  report = ds5_internal_build_usb_output_report(&output);
  assert(report.bytes[11] == 0x05);
}

static void test_rumble_sampling() {
  const ds5_rumble_keyframe keys[] = {{0,200,0},{100,100,80},{150,100,80},{210,0,0}};
  const auto sample = [&](uint32_t t, int left, int right, uint32_t next) {
    const auto value = ds5_sample_rumble(keys, 4, t);
    assert(value.left == left && value.right == right && value.time_ms == next);
  };
  sample(0, 200, 0, 8);
  sample(50, 150, 40, 58);
  sample(99, 101, 79, 100);
  sample(100, 100, 80, 150);
  sample(180, 50, 40, 188);
  sample(210, 0, 0, 0);
  sample(UINT32_MAX, 0, 0, 0);
}

static void test_rumble_playback() {
  HANDLE reader = nullptr;
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device(), ds5_close);
  device->info.transport = DS5_TRANSPORT_USB;
  assert(CreatePipe(&reader, &device->handle, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> receiver(reader, CloseHandle);
  const auto expect_report = [&](int left, int right, int blue) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    DWORD bytes = 0;
    while (!bytes) {
      assert(PeekNamedPipe(reader, nullptr, 0, nullptr, &bytes, nullptr));
      assert(std::chrono::steady_clock::now() < deadline);
      if (!bytes) std::this_thread::yield();
    }
    uint8_t report[48]{};
    assert(ReadFile(reader, report, sizeof(report), &bytes, nullptr) && bytes == sizeof(report));
    assert(report[4] == left && report[3] == right && report[47] == blue);
    if (!left && !right) assert((report[1] & 3) == 3);
  };
  uint32_t playing = 0;
  {
    // Hold the writer to prove submission doesn't wait for HID, and replace
    // a whole burst before it can issue even one stale report.
    std::lock_guard<std::mutex> output(device->mutex);
    const ds5_rumble_keyframe presets[] = {
      {100,145,220}, {70,120,185}, {190,220,240}, {285,30,48}, {660,35,60},
      {35,15,75}, {600,230,190}, {245,120,50}, {550,35,12}, {255,8,42}
    };
    for (int i = 0; i < 100; ++i) {
      const int index = i % 10;
      const auto& preset = presets[index];
      assert(ds5_play_effect(device.get(), static_cast<ds5_effect>(index), 128) == DS5_OK);
      const auto& player = device->effects;
      assert(player.frames[0].left == (preset.left + 1) / 2);
      assert(player.frames[0].right == (preset.right + 1) / 2);
      assert(player.frames[player.count - 1].time_ms == preset.time_ms);
    }
    const auto before_write = device->effects.generation;
    ds5_rumble_keyframe keys[] = {{0,65,92},{4999,65,92},{5000,0,0}};
    assert(ds5_play_rumble_sequence(device.get(), keys, 3) == DS5_OK);
    // Completion of an older feedback write cannot cancel the new sequence.
    ds5_cancel_effect_locked(device.get(), before_write);
    keys[0].left = 1;
    keys[1].left = 1;
    assert(ds5_effect_status(device.get(), &playing) == DS5_OK && playing);
  }
  expect_report(65, 92, 0);
  assert(ds5_set_lightbar(device.get(), 12, 34, 56) == DS5_OK);
  expect_report(65, 92, 56);
  DualSense::Controller::Trigger(device.get(), false).resistance(0.5f);
  expect_report(65, 92, 0);  // Trigger-only reports do not update the LEDs.
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && playing);
  assert(ds5_rumble_async(device.get(), 77, 88, 180) == DS5_OK);
  expect_report(77, 88, 56);
  expect_report(0, 0, 56);
  {
    std::lock_guard<std::mutex> output(device->mutex);
    assert(ds5_rumble_async(device.get(), 15, 16, 1) == DS5_OK);
    std::lock_guard<std::mutex> guard(device->effects.mutex);
    device->effects.start -= std::chrono::seconds(1);
  }
  expect_report(15, 16, 56);
  expect_report(0, 0, 56);
  assert(ds5_rumble_async(device.get(), 12, 24, 5000) == DS5_OK);
  expect_report(12, 24, 56);
  assert(ds5_stop_effect(device.get()) == DS5_OK);
  expect_report(0, 0, 56);
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && !playing);
  // The blocking API's delayed stop cannot override a newer request.
  auto legacy = std::async(std::launch::async, [&] {
    return ds5_set_haptic_pattern(device.get(), 3, 4, 150);
  });
  expect_report(3, 4, 56);
  assert(ds5_rumble_async(device.get(), 13, 27, 5000) == DS5_OK);
  expect_report(13, 27, 56);
  assert(legacy.get() == DS5_OK);
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && playing);
  assert(ds5_set_rumble(device.get(), 5, 6) == DS5_OK);
  expect_report(5, 6, 56);
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && !playing);
  assert(ds5_rumble_async(device.get(), 11, 22, 5000) == DS5_OK);
  expect_report(11, 22, 56);
  assert(ds5_reset_feedback(device.get()) == DS5_OK);
  expect_report(0, 0, 56);
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && !playing);
  assert(ds5_rumble_async(device.get(), 34, 43, 5000) == DS5_OK);
  expect_report(34, 43, 56);
  ds5_feedback frame{};
  ds5_feedback_init(&frame);
  frame.lightbar_b = 91;
  assert(ds5_set_feedback(device.get(), &frame) == DS5_OK);
  expect_report(0, 0, 91);
  assert(ds5_effect_status(device.get(), &playing) == DS5_OK && !playing);
  assert(ds5_rumble_async(device.get(), 9, 8, 5000) == DS5_OK);
  expect_report(9, 8, 91);
  device.reset();
  expect_report(0, 0, 91);
}

static void test_rumble_errors() {
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device(), ds5_close);
  auto* pad = device.get();
  uint32_t playing = 0;
  assert(ds5_rumble_async(nullptr, 1, 1, 10) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_rumble_async(pad, 1, 1, 0) == DS5_E_INVALID_ARGUMENT);
  pad->info.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_play_effect(pad, DS5_EFFECT_RELOAD, 120) == DS5_E_UNSUPPORTED_TRANSPORT);
  pad->info.transport = DS5_TRANSPORT_USB;
  assert(ds5_set_rumble(pad, 65, 92) == DS5_E_IO);
  assert(!pad->output.left_rumble && !pad->output.right_rumble);
  ds5_rumble_keyframe invalid[] = {{0,1,2},{0,0,0}};
  assert(ds5_play_rumble_sequence(pad, invalid, 2) == DS5_E_INVALID_ARGUMENT);
  invalid[1] = {10,0,1};
  assert(ds5_play_rumble_sequence(pad, invalid, 2) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_play_rumble_sequence(pad, invalid, 65) == DS5_E_INVALID_ARGUMENT);
  pad->haptics.running = true;
  assert(ds5_play_effect(pad, DS5_EFFECT_CORE, 80) == DS5_E_AUDIO);
  pad->haptics.running = false;
  assert(!pad->effects.worker.joinable());
  // Silence between two pulses still belongs to the classic rumble player.
  const ds5_rumble_keyframe gap[] = {{0,0,0},{5000,0,0},{5001,74,80},{5100,0,0}};
  assert(ds5_play_rumble_sequence(pad, gap, 4) == DS5_OK);
  const int16_t pcm[] = {0,0};
  assert(ds5_play_haptics_pcm_async(pad, pcm, 1) == DS5_E_AUDIO);
  assert(ds5_rumble_async(pad, 65, 92, 5000) == DS5_OK);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  ds5_result result;
  do {
    result = ds5_effect_status(pad, &playing);
    assert(std::chrono::steady_clock::now() < deadline);
    std::this_thread::yield();
  } while (playing);
  assert(result == DS5_E_IO);
  assert(!pad->output.left_rumble && !pad->output.right_rumble);
}

static void test_usb_feedback_frame() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  HANDLE reader = nullptr;
  assert(CreatePipe(&reader, &device.handle, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> receiver(reader, CloseHandle);
  std::unique_ptr<void, decltype(&CloseHandle)> sender(device.handle, CloseHandle);
  uint8_t report[48]{};
  const auto receive = [&]() {
    DWORD bytes = 0;
    assert(PeekNamedPipe(reader, nullptr, 0, nullptr, &bytes, nullptr));
    assert(bytes == sizeof(report));
    assert(ReadFile(reader, report, sizeof(report), &bytes, nullptr) && bytes == sizeof(report));
    assert(report[0] == 2 && report[2] == 0x15);
  };
  DualSense::Feedback frame;
  frame.lightbar(11, 22, 33).playerLeds(4).micLed(DS5_MIC_LED_PULSE).rumble(80, 90)
      .leftTrigger(DualSense::Controller::Triggers::sectionResistance(45, 190, 100))
      .rightTrigger(DualSense::Controller::Triggers::vibration(50, 240, 127, 10));
  assert(ds5_set_feedback(&device, &frame.native()) == DS5_OK);
  receive();
  assert(report[1] == 15 && report[3] == 90 && report[4] == 80 && report[9] == 2);
  assert(report[11] == 0x26 && report[20] == 10 && report[22] == 2);
  assert(report[23] == 45 && report[24] == 190 && report[25] == 100);
  assert(report[44] == 4 && report[45] == 11 && report[46] == 22 && report[47] == 33);
  assert(ds5_set_rumble(&device, 0, 0) == DS5_OK);
  receive();
  assert(report[1] == 3 && report[44] == 4 && report[46] == 22);
  assert(ds5_reset_feedback(&device) == DS5_OK);
  receive();
  assert(report[9] == 0 && report[11] == 5 && report[22] == 5 && report[45] == 11);
  ds5_feedback empty{};
  ds5_feedback_init(&empty);
  assert(empty.size == sizeof(empty) && empty.version == DS5_STRUCT_VERSION);
  assert(ds5_set_feedback(&device, &empty) == DS5_OK);
  receive();
  assert(report[1] == 15 && report[11] == 5 && report[22] == 5);
  assert(report[44] == 0 && report[45] == 0 && report[46] == 0 && report[47] == 0);
  device.haptics.running = true;
  assert(ds5_set_feedback(&device, &empty) == DS5_OK);
  receive();
  assert(report[1] == 12);
  assert(ds5_stop_effect(&device) == DS5_OK);
  receive();
  assert(report[1] == 0);
  device.haptics.running = false;
}

static void test_feedback_frame_errors_preserve_state() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  device.output.lightbar_b = 77;
  device.output.left_rumble = 53;
  ds5_feedback frame{};
  assert(ds5_set_feedback(&device, nullptr) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_set_feedback(&device, &frame) == DS5_E_INVALID_ARGUMENT);
  ds5_feedback_init(&frame);
  assert(ds5_set_feedback(nullptr, &frame) == DS5_E_INVALID_ARGUMENT);
  frame.version++;
  assert(ds5_set_feedback(&device, &frame) == DS5_E_INVALID_ARGUMENT);
  ds5_feedback_init(&frame);
  frame.player_leds = 32;
  assert(ds5_set_feedback(&device, &frame) == DS5_E_INVALID_ARGUMENT);
  frame.player_leds = 0;
  ds5_trigger_effect_weapon(&frame.right_trigger, 65, 36, 80);
  assert(ds5_set_feedback(&device, &frame) == DS5_E_INVALID_ARGUMENT);
  ds5_feedback_init(&frame);
  frame.right_rumble = 12;
  device.haptics.running = true;
  assert(ds5_set_feedback(&device, &frame) == DS5_E_AUDIO);
  device.haptics.running = false;
  device.info.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_set_feedback(&device, &frame) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_set_feedback(&device, &frame) == DS5_E_IO);
  assert(device.output.lightbar_b == 77 && device.output.left_rumble == 53 && device.output.right_rumble == 0);
}

static void test_usb_independent_trigger_writes() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  HANDLE reader = nullptr;
  assert(CreatePipe(&reader, &device.handle, nullptr, 0));
  std::unique_ptr<void, decltype(&CloseHandle)> receiver(reader, CloseHandle);
  std::unique_ptr<void, decltype(&CloseHandle)> sender(device.handle, CloseHandle);
  uint8_t packet[48]{};
  const auto receive = [&](uint8_t mask, uint8_t lights = 0) {
    DWORD size = 0;
    assert(ReadFile(receiver.get(), packet, sizeof(packet), &size, nullptr) && size == sizeof(packet));
    assert(packet[0] == 2 && packet[1] == mask && packet[2] == lights);
  };
  DualSense::Controller::Trigger left(&device, true);
  DualSense::Controller::Trigger right(&device, false);
  left.resistance(0.5f, 0.25f);
  receive(8);
  assert(packet[22] == 1 && packet[23] == 64 && packet[24] == 128 && packet[11] == 0);
  right.section(0.2f, 0.8f, 0.4f);
  receive(4);
  assert(packet[11] == 2 && packet[12] == 51 && packet[13] == 204 && packet[14] == 102 && packet[22] == 0);
  left.curve({1.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0.5f});
  receive(8);
  const uint8_t curve[11]{0x21, 1, 2, 7, 0, 0, 0x18};
  assert(std::memcmp(packet + 22, curve, sizeof(curve)) == 0);
  right.vibration(0.5f, 24);
  receive(4);
  assert(packet[11] == 0x26 && packet[12] == 255 && packet[13] == 3 && packet[20] == 24);
  left.off();
  receive(8);
  assert(packet[22] == 5 && packet[11] == 0);
  assert(ds5_set_lightbar(&device, 0, 0, 0) == DS5_OK);
  receive(0, 0x15);

  assert(ds5_set_rumble(&device, 37, 91) == DS5_OK);
  receive(3, 0x15);
  left.resistance(0.5f, 0.25f);
  receive(0x0b);
  assert(packet[3] == 91 && packet[4] == 37 && packet[22] == 1 && packet[11] == 0);
  right.curve({1.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0.5f});
  receive(0x07);
  assert(packet[3] == 91 && packet[4] == 37 && std::memcmp(packet + 11, curve, sizeof(curve)) == 0);
  assert(ds5_set_rumble(&device, 0, 63) == DS5_OK);
  receive(3, 0x15);
  left.off();
  receive(0x0b);
  assert(packet[3] == 63 && packet[4] == 0 && packet[22] == 5);
  assert(ds5_set_rumble(&device, 0, 0) == DS5_OK);
  receive(3, 0x15);
  right.off();
  receive(4);
  assert(packet[3] == 0 && packet[4] == 0 && packet[11] == 5);
}

static void test_usb_trigger_validation() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  uint8_t curve[10]{};
  assert(ds5_set_trigger_curve(&device, 1, curve, 9) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_set_trigger_curve(&device, 1, nullptr, 10) == DS5_E_INVALID_ARGUMENT);
  ds5_trigger_effect effect{};
  ds5_trigger_effect_section_resistance(&effect, 60, 20, 80);
  assert(ds5_set_trigger_effect(&device, 1, &effect) == DS5_E_INVALID_ARGUMENT);
  ds5_trigger_effect_constant_resistance(&effect, 30, 80);
  assert(ds5_set_trigger_effect(&device, 1, &effect) == DS5_E_IO);
  assert(device.output.left_trigger.mode == DS5_TRIGGER_EFFECT_OFF);
  bool rejected = false;
  try {
    DualSense::Controller::Trigger(&device, false).resistance(1.1f);
  } catch (const DualSense::Error& error) {
    rejected = std::strstr(error.what(), "[0, 1]") != nullptr;
  }
  assert(rejected);
}

static ds5_state usb_snapshot(uint32_t ticks) {
  ds5_state state{};
  ds5_state_init(&state);
  state.transport = DS5_TRANSPORT_USB;
  state.raw_report_size = 64;
  state.raw_report[0] = 1;
  std::memcpy(state.raw_report + 28, &ticks, sizeof(ticks));
  return state;
}

static ds5_state parse_usb_contacts(uint32_t ticks, ds5_touch_point first, ds5_touch_point second) {
  uint8_t report[64]{1};
  std::memcpy(report + 28, &ticks, sizeof(ticks));
  const auto encode = [](uint8_t* slot, ds5_touch_point point) {
    slot[0] = point.active ? point.id : 0x80;
    slot[1] = static_cast<uint8_t>(point.x);
    slot[2] = static_cast<uint8_t>((point.x >> 8) | (point.y << 4));
    slot[3] = static_cast<uint8_t>(point.y >> 4);
  };
  encode(report + 33, first);
  encode(report + 37, second);
  ds5_state state{};
  assert(ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state) == DS5_OK);
  return state;
}

static void test_usb_gestures() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  uint32_t ticks = UINT32_MAX - 160000;
  const ds5_touch_point start{1, 7, 800, 500};
  auto feed = [&](ds5_touch_point first, ds5_touch_point second = {}, uint32_t ms = 50) {
    ticks += ms * 3000;
    auto state = parse_usb_contacts(ticks, first, second);
    ds5_gesture event{};
    assert(ds5_get_gesture(&device, &state, &event) == DS5_OK);
    return event;
  };
  assert(feed(start) == DS5_GESTURE_NONE && feed({}) == DS5_GESTURE_TAP);
  assert(feed({}, {}, 0) == DS5_GESTURE_NONE);
  for (int i = 0; i < 10; ++i) assert(feed(start) == DS5_GESTURE_NONE);
  assert(feed(start) == DS5_GESTURE_HOLD);
  assert(feed(start) == DS5_GESTURE_NONE && feed({}) == DS5_GESTURE_NONE);
  auto swipe = [&](uint16_t x, uint16_t y) {
    assert(feed(start) == DS5_GESTURE_NONE);
    const auto event = feed({}, {1, 7, x, y});
    const auto release = feed({});
    assert(event == DS5_GESTURE_NONE || release == DS5_GESTURE_NONE);
    return event == DS5_GESTURE_NONE ? release : event;
  };
  assert(swipe(560, 500) == DS5_GESTURE_SWIPE_LEFT);
  assert(swipe(1040, 500) == DS5_GESTURE_SWIPE_RIGHT);
  assert(swipe(800, 260) == DS5_GESTURE_SWIPE_UP);
  assert(swipe(800, 740) == DS5_GESTURE_SWIPE_DOWN);
  assert(swipe(1039, 500) == DS5_GESTURE_NONE);
  assert(swipe(864, 500) == DS5_GESTURE_TAP);
  assert(feed(start) == DS5_GESTURE_NONE);
  assert(feed(start, {1, 8, 900, 600}) == DS5_GESTURE_NONE);
  assert(feed(start) == DS5_GESTURE_NONE && feed({}) == DS5_GESTURE_NONE);
  assert(feed(start) == DS5_GESTURE_NONE && feed({1, 8, 400, 500}) == DS5_GESTURE_NONE);
  assert(feed({}) == DS5_GESTURE_NONE);
  assert(feed(start) == DS5_GESTURE_NONE && feed({}, {}, 101) == DS5_GESTURE_NONE);
  auto state = usb_snapshot(0);
  ds5_gesture event{};
  assert(ds5_get_gesture(&device, &state, nullptr) == DS5_E_INVALID_ARGUMENT);
  state.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_get_gesture(&device, &state, &event) == DS5_E_UNSUPPORTED_TRANSPORT);
}

static void test_usb_swipes_after_hold() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  uint32_t ticks = 0;
  auto feed = [&](uint16_t x, uint16_t y) {
    ticks += 150000;
    auto state = parse_usb_contacts(ticks, {1, 2, x, y}, {});
    ds5_gesture event{};
    assert(ds5_get_gesture(&device, &state, &event) == DS5_OK);
    return event;
  };
  for (int i = 0; i < 180; ++i) {
    assert(feed(800, 500) == (i == 10 ? DS5_GESTURE_HOLD : DS5_GESTURE_NONE));
  }
  assert(feed(500, 500) == DS5_GESTURE_SWIPE_LEFT);
  assert(feed(200, 500) == DS5_GESTURE_NONE);
  assert(feed(439, 500) == DS5_GESTURE_NONE);
  assert(feed(440, 500) == DS5_GESTURE_SWIPE_RIGHT);
  assert(feed(440, 220) == DS5_GESTURE_SWIPE_UP);
  assert(feed(440, 720) == DS5_GESTURE_SWIPE_DOWN);
}

static void test_usb_orientation() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  device.gyro_scale = {1, 1, 1};
  float w, x, y, z;
  auto read = [&](const ds5_state& state) {
    return ds5_get_orientation(&device, &state, &w, &x, &y, &z);
  };
  uint32_t ticks = UINT32_MAX - 1000;
  assert(read(usb_snapshot(ticks)) == DS5_OK && w == 1 && x == 0 && y == 0 && z == 0);
  for (int i = 0; i < 100; ++i) {
    ticks += 30000;
    auto state = usb_snapshot(ticks);
    state.gyro_z = 90;
    assert(read(state) == DS5_OK && read(state) == DS5_OK);
  }
  assert(std::fabs(w - 0.707107f) < 0.00001f && std::fabs(z - w) < 0.00001f);
  auto gap = usb_snapshot(ticks + 600000);
  gap.gyro_y = 1000;
  assert(read(gap) == DS5_OK && y == 0);
  ds5_reset_orientation(&device);
  assert(read(gap) == DS5_OK && w == 1 && z == 0);
  gap.raw_report_size = 31;
  assert(read(gap) == DS5_E_INVALID_ARGUMENT);
  gap.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(read(gap) == DS5_E_UNSUPPORTED_TRANSPORT);
  assert(ds5_get_orientation(&device, &gap, nullptr, &x, &y, &z) == DS5_E_INVALID_ARGUMENT);
}

static void test_usb_tilt_correction() {
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  device.gyro_scale = {1, 1, 1};
  float w, x, y, z;
  for (uint32_t i = 0; i <= 202; ++i) {
    auto state = usb_snapshot(i * 30000);
    state.accel_y = i == 2 ? 16000 : 8192;
    state.gyro_x = i == 1 ? 1000 : 0;
    assert(ds5_get_orientation(&device, &state, &w, &x, &y, &z) == DS5_OK);
    if (i == 2) assert(std::fabs(x - 0.087156f) < 0.00001f);
  }
  assert(std::fabs(x) < 0.002f && std::fabs(w - 1) < 0.00001f);
}

static void test_usb_gyro_calibration() {
  uint8_t calibration[41]{0x05, 0, 0, 0, 0, 0, 0, 64, 0, 0xc0, 0xff, 32, 0, 0xe0, 0xff,
                          16, 0, 0xf0, 0xff, 4, 0, 4, 0};
  ds5_device device{};
  device.info.transport = DS5_TRANSPORT_USB;
  auto& scale = device.gyro_scale;
  assert(!ds5_internal_gyro_scale(calibration, 40, scale));
  assert(ds5_internal_gyro_scale(calibration, sizeof(calibration), scale));
  calibration[15] = calibration[17] = calibration[18] = 0;
  assert(!ds5_internal_gyro_scale(calibration, sizeof(calibration), scale));
  ds5_state state{};
  ds5_state_init(&state);
  state.transport = DS5_TRANSPORT_USB;
  state.gyro_x = 32;
  state.gyro_y = -24;
  state.gyro_z = 16;
  float x = 0, y = 0, z = 0;
  assert(ds5_get_gyro_dps(&device, &state, &x, &y, &z) == DS5_OK);
  assert(x == 2 && y == -3 && z == 4);
  assert(ds5_get_gyro_dps(&device, &state, nullptr, &y, &z) == DS5_E_INVALID_ARGUMENT);
  state.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_get_gyro_dps(&device, &state, &x, &y, &z) == DS5_E_UNSUPPORTED_TRANSPORT);
}

static void test_normalized_touch_coordinates() {
  ds5_state state{};
  state.touch[0] = {1, 12, 0, 1079};
  state.touch[1] = {1, 15, 1919, 0};
  auto fingers = DualSense::Controller::touchpad(state);
  assert(fingers[0].active && fingers[0].id == 12 && fingers[0].x == 0 && fingers[0].y == 1);
  assert(fingers[1].active && fingers[1].id == 15 && fingers[1].x == 1 && fingers[1].y == 0);
  state.touch[0].active = 0;
  state.touch[1].y = 4095;
  fingers = DualSense::Controller::touchpad(state);
  assert(!fingers[0].active && fingers[0].y == 0);
  assert(fingers[1].y == 1);
}

static void test_touchpad_parser_decodes_two_fingers() {
  unsigned char report[64]{};
  report[0] = 0x01;
  report[8] = DS5_DPAD_NONE;
  report[33] = 0x05;
  report[34] = 0x34;
  report[35] = 0x12;
  report[36] = 0x36;
  report[37] = 0x06;
  report[38] = 0xbc;
  report[39] = 0x45;
  report[40] = 0x21;

  ds5_state state{};
  ds5_result result = ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state);
  assert(result == DS5_OK);
  assert(state.touch[0].active == 1u);
  assert(state.touch[0].id == 5u);
  assert(state.touch[0].x == 0x234u);
  assert(state.touch[0].y == 0x361u);
  assert(state.touch[1].active == 1u);
  assert(state.touch[1].id == 6u);
  assert(state.touch[1].x == 0x5bcu);
  assert(state.touch[1].y == 0x214u);
  report[37] |= 0x80;
  assert(ds5_internal_parse_input_report(report, sizeof(report), DS5_TRANSPORT_USB, &state) == DS5_OK);
  assert(state.touch[0].active && !state.touch[1].active);
}

static void test_haptic_stream_blocks() {
  uint32_t requested = 0;
  auto generate = [](int16_t* stereo, uint32_t capacity, void* user) -> uint32_t {
    *static_cast<uint32_t*>(user) = capacity;
    stereo[0] = -32768;
    stereo[1] = 16384;
    return 1;
  };
  ds5_haptic_source source{generate, &requested};
  uint32_t frames = 1000;
  float mix[4]{};
  assert(source.render(reinterpret_cast<uint8_t*>(mix), true, frames) == DS5_OK);
  assert(requested == 480 && frames == 1);
  assert(mix[0] == 0 && mix[1] == 0 && mix[2] == -1 && mix[3] == 0.5f);
  int16_t pcm[4]{};
  auto* bytes = reinterpret_cast<uint8_t*>(pcm);
  assert(source.render(bytes, false, frames) == DS5_OK && frames == 1 && requested == 1);
  assert(pcm[0] == 0 && pcm[1] == 0 && pcm[2] == -32768 && pcm[3] == 16384);
  source.callback = [](int16_t*, uint32_t, void*) { return 0u; };
  assert(source.render(bytes, false, frames) == DS5_OK && !frames);
  source.callback = [](int16_t*, uint32_t capacity, void*) { return capacity + 1; };
  frames = 1;
  assert(source.render(bytes, false, frames) == DS5_E_INVALID_ARGUMENT);
  ds5_device device{};
  assert(ds5_haptics_stream_start(&device, generate, &requested) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_haptics_stream_start(&device, nullptr, nullptr) == DS5_E_INVALID_ARGUMENT);
  device.output.left_rumble = 1;
  assert(ds5_haptics_stream_start(&device, generate, &requested) == DS5_E_AUDIO);
}

static void test_waveform_haptics() {
  const int16_t stereo[]{-32768, 1, 20, 32767};
  int16_t quad[8]{};
  ds5_fill_controller_pcm(ds5_audio_target::haptics, stereo, 2, quad);
  const int16_t expected[]{0, 0, -32768, 1, 0, 0, 20, 32767};
  assert(std::memcmp(quad, expected, sizeof(quad)) == 0);
  ds5_fill_controller_pcm(ds5_audio_target::speaker, stereo, 2, quad);
  const int16_t speaker[]{0, -32768, 0, 0, 0, 1, 0, 0};
  assert(std::memcmp(quad, speaker, sizeof(quad)) == 0);
  ds5_device device{};
  DualSense::Controller::Haptics haptics(&device);
  assert(!haptics.playing());
  assert(ds5_play_haptics_pcm_async(&device, stereo, 2) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_play_haptics_pcm_async(&device, nullptr, 2) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_play_haptics_pcm_async(&device, stereo, UINT32_MAX) == DS5_E_INVALID_ARGUMENT);
  device.output.right_rumble = 1;
  assert(ds5_play_haptics_pcm_async(&device, stereo, 2) == DS5_E_AUDIO);
  device.output.right_rumble = 0;
  device.haptics.running = true;
  assert(ds5_set_rumble(&device, 1, 0) == DS5_E_AUDIO);
  device.haptics.running = false;
  haptics.playAsync(stereo, 2);
  haptics.stop();
  ds5_stop_haptics(nullptr);
}

static void test_async_speaker() {
  std::unique_ptr<ds5_device, decltype(&ds5_close)> device(new ds5_device, ds5_close);
  uint32_t playing = 1;
  int16_t sample = 10;
  assert(ds5_speaker_status(nullptr, &playing) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_speaker_status(device.get(), nullptr) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_speaker_status(device.get(), &playing) == DS5_OK && !playing);
  assert(ds5_play_speaker_pcm_async(device.get(), &sample, 0) == DS5_E_INVALID_ARGUMENT);
  device->info.transport = DS5_TRANSPORT_USB;
  assert(ds5_play_speaker_pcm_async(device.get(), &sample, 1) == DS5_OK);
  ds5_result status = DS5_OK;
  for (int i = 0; i < 200; ++i) {
    status = ds5_speaker_status(device.get(), &playing);
    if (!playing) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  assert(!playing && status == DS5_E_NOT_FOUND && *ds5_get_last_error());
  assert(ds5_play_speaker_pcm_async(device.get(), &sample, 1) == DS5_OK);
  ds5_stop_speaker(device.get());
  ds5_stop_speaker(device.get());
  ds5_stop_speaker(nullptr);
  assert(ds5_play_speaker_pcm_async(device.get(), &sample, 1) == DS5_OK);
}

static void test_speaker_route_and_input_validation() {
  const auto report = ds5_internal_build_speaker_report();
  assert(report.size == 48u && report.bytes[0] == 2);
  const uint8_t expected[48]{2, 0xa0, 0x80, 0, 0, 0, 0x54, 0, 0x30};
  assert(std::memcmp(report.bytes, expected, 38) == 0);
  assert(report.bytes[38] == 0x02);
  for (size_t index = 39; index < report.size; ++index) assert(report.bytes[index] == 0);
  ds5_device device{};
  int16_t sample = 0;
  assert(ds5_play_speaker_pcm(nullptr, &sample, 1) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_play_speaker_pcm(&device, nullptr, 1) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_play_speaker_pcm(&device, &sample, 0) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_play_speaker_pcm(&device, &sample, UINT32_MAX) == DS5_E_INVALID_ARGUMENT);
  device.info.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_play_speaker_pcm(&device, &sample, 1) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_play_speaker_pcm(&device, &sample, 1) == DS5_E_NOT_FOUND);
}

static void test_usb_headphones() {
  ds5_device device{};
  uint32_t flags = 0;
  assert(ds5_get_jack_status(&device, &flags) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_get_jack_status(&device, nullptr) == DS5_E_INVALID_ARGUMENT);
  const int16_t stereo[]{-17, 45, 32, -51};
  assert(ds5_play_headphones_pcm_async(&device, stereo, 2) == DS5_E_NOT_INITIALIZED);
  device.jack_flags = DS5_JACK_MICROPHONE;
  assert(ds5_play_headphones_pcm_async(&device, stereo, 2) == DS5_E_NOT_FOUND);
  assert(!device.speaker.worker.joinable());
  int16_t quad[8]{};
  ds5_fill_controller_pcm(ds5_audio_target::headphones, stereo, 2, quad);
  const int16_t expected[]{-17, 45, 0, 0, 32, -51, 0, 0};
  assert(std::memcmp(quad, expected, sizeof(quad)) == 0);
  const auto report = ds5_internal_build_headphones_report();
  assert(report.size == 48 && report.bytes[0] == 2 && report.bytes[1] == 0x80);
  for (uint32_t i = 2; i < report.size; ++i) assert(!report.bytes[i]);
}

static void test_controller_microphone_startup() {
  ds5_device device{};
  ds5_audio_capture* capture = nullptr;
  auto callback = [](const void*, uint32_t, const ds5_audio_format*, void*) {};
  assert(ds5_microphone_start(nullptr, callback, nullptr, &capture) == DS5_E_INVALID_ARGUMENT);
  device.info.transport = DS5_TRANSPORT_BLUETOOTH;
  assert(ds5_microphone_start(&device, callback, nullptr, &capture) == DS5_E_UNSUPPORTED_TRANSPORT);
  device.info.transport = DS5_TRANSPORT_USB;
  assert(ds5_microphone_start(&device, nullptr, nullptr, &capture) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_microphone_start(&device, callback, nullptr, &capture) == DS5_E_NOT_FOUND);
  assert(!capture && *ds5_get_last_error());
  ds5_audio_format format{};
  assert(ds5_audio_capture_start(nullptr, "missing", &format, callback, nullptr, &capture) == DS5_E_INVALID_ARGUMENT);
  assert(ds5_audio_capture_start(nullptr, "missing", nullptr, callback, nullptr, &capture) == DS5_E_AUDIO);
  assert(!capture && *ds5_get_last_error());
  assert(ds5_audio_capture_status(nullptr) == DS5_E_INVALID_ARGUMENT);
  ds5_audio_capture_stop(nullptr);
}

static void test_wav_pcm_loader_reads_commander_asset() {
  std::vector<uint8_t> pcm;
  ds5_audio_format format{};
  assert(ds5_tool_load_wav_pcm16("assets/commander_ready.wav", pcm, format));
  assert(!pcm.empty());
  assert(format.sample_rate == 48000u);
  assert(format.channels == 2u);
  assert(format.bits_per_sample == 16u);
}

static void test_ship_controls_map_dualsense_state_and_move_forward() {
  ds5_state state{};
  state.left_stick_x = 255;
  state.left_stick_y = 0;
  state.right_stick_x = 255;
  state.right_trigger = 0;
  state.left_trigger = 0;

  ShipInput input = ds5_demo_input_from_state(state);
  assert(input.strafe > 0.99f);
  assert(input.moveForward > 0.99f);
  assert(input.yaw == 0.0f);
  assert(input.pitch == 0.0f);
  assert(input.roll == 0.0f);
  assert(input.throttle == 0.0f);
  assert(input.brake == 0.0f);

  ShipPose pose{};
  ds5_demo_step_ship(pose, input, 0.5f);
  assert(pose.speed == 0.0f);
  assert(pose.z > 0.0f);
  assert(pose.x > 0.0f);
  assert(pose.yaw == 0.0f);

  ShipFeedback feedback = ds5_demo_feedback_from_ship(pose, input);
  assert(feedback.left_rumble == 0);
  assert(feedback.right_rumble == 0);
}

static void test_left_stick_right_strafes_ship_without_yawing() {
  ds5_state state{};
  state.left_stick_x = 255;
  state.left_stick_y = 128;

  ShipInput input = ds5_demo_input_from_state(state);
  assert(input.strafe > 0.99f);
  assert(input.moveForward == 0.0f);
  assert(input.throttle == 0.0f);
  assert(input.brake == 0.0f);
  assert(input.yaw == 0.0f);

  ShipPose pose{};
  ds5_demo_step_ship(pose, input, 0.5f);
  assert(pose.x > 0.0f);
  assert(std::fabs(pose.z) < 0.0001f);
  assert(pose.yaw == 0.0f);
}

static void test_left_stick_down_moves_ship_backward() {
  ds5_state state{};
  state.left_stick_x = 128;
  state.left_stick_y = 255;

  ShipInput input = ds5_demo_input_from_state(state);
  assert(input.pitch == 0.0f);
  assert(input.moveForward < -0.99f);
  assert(input.throttle == 0.0f);
  assert(input.brake == 0.0f);

  ShipPose pose{};
  ds5_demo_step_ship(pose, input, 0.5f);
  assert(pose.speed == 0.0f);
  assert(pose.z < 0.0f);
}

static void test_r2_only_fires_and_does_not_throttle_ship() {
  ds5_state soft{};
  soft.left_stick_x = 128;
  soft.left_stick_y = 128;
  soft.right_trigger = 32;

  ds5_state boost{};
  boost.left_stick_x = 128;
  boost.left_stick_y = 128;
  boost.right_trigger = 240;

  ShipInput soft_input = ds5_demo_input_from_state(soft);
  ShipInput boost_input = ds5_demo_input_from_state(boost);

  assert(soft_input.throttle == 0.0f);
  assert(boost_input.throttle == 0.0f);
  assert(soft_input.moveForward == 0.0f);
  assert(boost_input.moveForward == 0.0f);
}

static void test_r2_light_bullet_threshold_uses_raw_trigger() {
  assert(!ds5_demo_r2_fires_light_bullet(0.0f));
  assert(!ds5_demo_r2_fires_light_bullet(32.0f / 255.0f));
  assert(ds5_demo_r2_fires_light_bullet(128.0f / 255.0f));
}

static void test_light_bullet_spawns_from_ship_nose() {
  ShipPose pose{};
  ShipBullet forward = ds5_demo_spawn_light_bullet(pose);
  assert(forward.z > pose.z);
  assert(std::fabs(forward.x - pose.x) < 0.0001f);
  assert(forward.vz > 0.0f);

  pose.yaw = 1.5707963f;
  ShipBullet right = ds5_demo_spawn_light_bullet(pose);
  assert(right.x > pose.x);
  assert(std::fabs(right.vz) < 0.001f);

  pose.yaw = 0.0f;
  pose.pitch = 0.55f;
  ShipBullet down = ds5_demo_spawn_light_bullet(pose);
  assert(down.y < pose.y);
  assert(down.vy < 0.0f);
}

static void test_light_bullets_move_and_expire() {
  std::vector<ShipBullet> bullets;
  bullets.push_back(ds5_demo_spawn_light_bullet(ShipPose{}, 10.0f, 0.5f));
  ds5_demo_update_light_bullets(bullets, 0.25f);
  assert(bullets.size() == 1u);
  assert(bullets[0].z > 2.45f);
  ds5_demo_update_light_bullets(bullets, 0.25f);
  assert(bullets.empty());
}

static void test_ship_moves_along_heading_not_pitch() {
  ShipPose pose{};
  pose.pitch = 1.0f;
  pose.yaw = 1.5707963f;
  ShipInput input{};
  input.throttle = 1.0f;

  ds5_demo_step_ship(pose, input, 0.5f);
  assert(pose.speed > 0.0f);
  assert(pose.x > 0.0f);
  assert(std::fabs(pose.y) < 0.0001f);
  assert(std::fabs(pose.z) < 0.0001f);
}

static void test_left_stick_forward_uses_view_pitch_for_vertical_flight() {
  ShipPose pose{};
  ShipInput input{};
  input.moveForward = 1.0f;

  ds5_demo_step_ship_tuned(pose, input, 0.5f, 2.25f, 2.8f, 18.0f, 24.0f, 1.7f, 0.0f, 0.55f);

  assert(pose.y > 0.0f);
  assert(pose.z > 0.0f);
}

static void test_r2_thrust_uses_view_pitch_for_forward_flight() {
  ShipPose pose{};
  ShipInput input{};
  input.throttle = 1.0f;

  ds5_demo_step_ship_tuned(pose, input, 0.5f, 2.25f, 2.8f, 18.0f, 24.0f, 1.7f, 0.0f, 0.45f);

  assert(pose.speed > 0.0f);
  assert(pose.y > 0.0f);
  assert(pose.z > 0.0f);
}

static void test_neutral_view_pitch_keeps_left_stick_level() {
  ShipPose pose{};
  ShipInput input{};
  input.moveForward = 1.0f;

  ds5_demo_step_ship_tuned(pose, input, 0.5f, 2.25f, 2.8f, 18.0f, 24.0f, 1.7f, 0.0f, 0.0f);

  assert(std::fabs(pose.y) < 0.0001f);
  assert(pose.z > 0.0f);
}

static void test_engine_flame_only_when_flying_forward() {
  ShipPose pose{};
  ShipInput idle{};
  assert(ds5_demo_engine_flame_intensity(pose, idle) == 0.0f);

  ShipInput forward{};
  forward.moveForward = 0.7f;
  assert(ds5_demo_engine_flame_intensity(pose, forward) > 0.6f);

  ShipInput backward{};
  backward.moveForward = -1.0f;
  assert(ds5_demo_engine_flame_intensity(pose, backward) == 0.0f);

  pose.speed = 12.0f;
  assert(ds5_demo_engine_flame_intensity(pose, idle) > 0.4f);
}

static void test_camera_recenters_behind_ship_when_moving_without_manual_camera() {
  ShipControlConfig config{};
  ShipCameraState camera{};
  camera.yaw = 1.0f;
  camera.pitch = -0.5f;
  SpaceShipInputFrame input{};
  input.flight.throttle = 1.0f;

  ds5_demo_update_camera(camera, input, config, 0.2f);
  assert(camera.yaw < 1.0f);
  assert(camera.pitch > -0.5f);
}

static void test_camera_follow_lags_behind_direct_ship_movement() {
  ShipCameraState camera{};
  ShipPose pose{};
  ds5_demo_update_camera_follow(camera, pose, 0.016f);

  pose.x = 10.0f;
  ds5_demo_update_camera_follow(camera, pose, 0.016f);
  assert(camera.followX > 0.0f);
  assert(camera.followX < pose.x);
}

static void test_ship_feedback_increases_right_trigger_force_with_speed() {
  ShipPose slow{};
  slow.speed = 0.0f;
  ShipInput input{};
  input.throttle = 1.0f;
  ShipFeedback low = ds5_demo_feedback_from_ship(slow, input);

  ShipPose fast{};
  fast.speed = 24.0f;
  ShipFeedback high = ds5_demo_feedback_from_ship(fast, input);

  assert(low.right_trigger.mode == DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE);
  assert(high.right_trigger.force > low.right_trigger.force);
  assert(low.right_trigger.force >= 70);
}

static void test_ship_feedback_uses_light_rumble_and_near_zero_idle() {
  ShipPose idle_pose{};
  ShipInput idle_input{};
  ShipFeedback idle = ds5_demo_feedback_from_ship(idle_pose, idle_input);
  assert(idle.left_rumble == 0);
  assert(idle.right_rumble == 0);

  ShipPose fast{};
  fast.speed = 32.0f;
  ShipInput thrust{};
  thrust.throttle = 1.0f;
  ShipFeedback active = ds5_demo_feedback_from_ship(fast, thrust);
  assert(active.right_rumble > 0);
  assert(active.right_rumble <= 90);
}

static void test_r2_boost_feedback_is_stronger_than_cruise() {
  ShipPose pose{};
  ShipInput cruise{};
  cruise.throttle = 0.55f;
  ShipInput boost{};
  boost.throttle = 0.96f;

  ShipFeedback cruise_feedback = ds5_demo_feedback_from_ship(pose, cruise);
  ShipFeedback boost_feedback = ds5_demo_feedback_from_ship(pose, boost);

  assert(boost_feedback.right_trigger.force > cruise_feedback.right_trigger.force);
  assert(boost_feedback.right_rumble > cruise_feedback.right_rumble);
  assert(std::strcmp(boost_feedback.event_name, "boost") == 0);
}

static void test_ship_feedback_increases_left_trigger_force_with_brake() {
  ShipPose pose{};
  ShipInput coast{};
  ShipInput brake{};
  brake.brake = 1.0f;

  ShipFeedback low = ds5_demo_feedback_from_ship(pose, coast);
  ShipFeedback high = ds5_demo_feedback_from_ship(pose, brake);

  assert(high.left_trigger.force > low.left_trigger.force);
  assert(high.left_rumble > low.left_rumble);
}

static void test_trigger_mode_cycles_and_changes_r2_behavior() {
  ShipTriggerMode mode = ShipTriggerMode::Flight;
  mode = ds5_demo_next_trigger_mode(mode);
  assert(mode == ShipTriggerMode::Light);
  mode = ds5_demo_next_trigger_mode(mode);
  assert(mode == ShipTriggerMode::Heavy);
  mode = ds5_demo_next_trigger_mode(mode);
  assert(mode == ShipTriggerMode::Charge);
  mode = ds5_demo_next_trigger_mode(mode);
  assert(mode == ShipTriggerMode::Off);
  mode = ds5_demo_next_trigger_mode(mode);
  assert(mode == ShipTriggerMode::Flight);

  ShipPose pose{};
  pose.speed = 16.0f;
  ShipInput input{};
  input.throttle = 0.7f;
  ShipFeedback light = ds5_demo_feedback_from_ship(pose, input, ShipTriggerMode::Light);
  ShipFeedback heavy = ds5_demo_feedback_from_ship(pose, input, ShipTriggerMode::Heavy);
  ShipFeedback charge = ds5_demo_feedback_from_ship(pose, input, ShipTriggerMode::Charge);
  ShipFeedback off = ds5_demo_feedback_from_ship(pose, input, ShipTriggerMode::Off);
  assert(heavy.right_trigger.force > light.right_trigger.force);
  assert(charge.right_trigger.mode == DS5_TRIGGER_EFFECT_SECTION_RESISTANCE);
  assert(off.right_trigger.mode == DS5_TRIGGER_EFFECT_OFF);
}

static void test_r2_auto_fire_trigger_uses_vibration_effect() {
  ds5_trigger_effect effect = ds5_demo_r2_auto_fire_trigger_effect();
  assert(effect.mode == DS5_TRIGGER_EFFECT_VIBRATION);
  assert(effect.force >= 200);
  assert(effect.frequency >= 20);
  assert(effect.start_position < effect.end_position);

  ds5_trigger_effect rapid = ds5_demo_r2_auto_fire_trigger_effect(ShipFeedbackZoneKind::Rapid);
  ds5_trigger_effect heavy = ds5_demo_r2_auto_fire_trigger_effect(ShipFeedbackZoneKind::Heavy);
  assert(rapid.frequency > effect.frequency);
  assert(heavy.force > effect.force);
}

static void test_feedback_zones_detect_pose_and_change_feedback() {
  std::vector<ShipFeedbackZone> zones = {
      {ShipFeedbackZoneKind::Pulse, 4.0f, 0.0f, 0.0f, 2.0f},
      {ShipFeedbackZoneKind::Heavy, 12.0f, 0.0f, 0.0f, 2.0f},
  };
  ShipPose pose{};
  assert(ds5_demo_find_feedback_zone(pose, zones) == ShipFeedbackZoneKind::None);
  pose.x = 4.5f;
  assert(ds5_demo_find_feedback_zone(pose, zones) == ShipFeedbackZoneKind::Pulse);
  pose.x = 12.0f;
  assert(ds5_demo_find_feedback_zone(pose, zones) == ShipFeedbackZoneKind::Heavy);

  ShipFeedback feedback{};
  ds5_demo_apply_zone_feedback(feedback, ShipFeedbackZoneKind::Heavy);
  assert(feedback.right_rumble >= 90);
  assert(feedback.right_trigger.force >= 190);
}

static void test_target_lock_selects_target_inside_angle_and_distance() {
  ShipControlConfig config{};
  config.autoFollowMaxDistance = 50.0f;
  config.targetLockAngle = 25.0f;
  ShipPose pose{};
  std::vector<ShipTarget> targets = {
      {1, 0.0f, 0.0f, 25.0f, true},
      {2, 30.0f, 0.0f, 25.0f, true},
      {3, 0.0f, 0.0f, 80.0f, true},
  };
  assert(ds5_demo_find_lock_target(pose, targets, config) == 0);
}

static void test_target_lock_filters_close_targets_outside_angle() {
  ShipControlConfig config{};
  config.autoFollowMaxDistance = 100.0f;
  config.targetLockAngle = 20.0f;
  ShipPose pose{};
  std::vector<ShipTarget> targets = {
      {1, 8.0f, 0.0f, 0.0f, true},
      {2, 0.0f, 0.0f, 40.0f, true},
  };
  assert(ds5_demo_find_lock_target(pose, targets, config) == 1);
}

static void test_auto_follow_adds_assist_without_overriding_player() {
  ShipControlConfig config{};
  config.autoFollowStrength = 0.25f;
  ShipPose pose{};
  ShipTarget target{1, 10.0f, 0.0f, 20.0f, true};
  ShipInput player{};
  player.yaw = -0.2f;
  ShipDebugState debug{};
  ShipInput assisted = ds5_demo_apply_auto_follow(pose, player, &target, config, debug);
  assert(assisted.yaw > player.yaw);
  assert(assisted.yaw < 1.0f);
  assert(debug.followStrength == config.autoFollowStrength);
}

static void test_motion_control_roll_and_dodge_can_be_disabled() {
  ShipControlConfig config{};
  config.motionControlEnabled = true;
  config.gyroSensitivity = 0.001f;
  config.motionDodgeThreshold = 1000.0f;
  ds5_state state{};
  state.gyro_x = 1500;
  state.gyro_y = -1200;
  state.gyro_z = 2000;
  state.accel_y = 8000;
  state.accel_z = 1200;
  ShipMotionControl motion{};
  ShipInput attitude = motion.updateAttitude(state, config);
  assert(attitude.pitch > 0.0f);
  assert(attitude.yaw > 0.0f);
  assert(attitude.roll > 0.0f);
  assert(motion.detectDodge(state, config));

  ds5_state baseline{};
  baseline.accel_y = 8000;
  baseline.accel_z = 1200;
  ShipMotionControl tilt_motion{};
  tilt_motion.updateAttitude(baseline, config);
  ds5_state tilted = baseline;
  tilted.accel_x = 2400;
  tilted.accel_z = 3200;
  ShipInput tilt_attitude = tilt_motion.updateAttitude(tilted, config);
  assert(tilt_attitude.pitch > 0.0f);
  assert(tilt_attitude.roll > 0.0f);

  ShipControlConfig disabled = config;
  disabled.motionControlEnabled = false;
  ShipMotionControl disabled_motion{};
  ShipInput disabled_attitude = disabled_motion.updateAttitude(state, disabled);
  assert(disabled_attitude.pitch == 0.0f);
  assert(disabled_attitude.yaw == 0.0f);
  assert(disabled_attitude.roll == 0.0f);
  assert(!disabled_motion.detectDodge(state, disabled));
}

static void test_motion_axis_mapping_is_configurable() {
  ShipControlConfig config{};
  config.motionControlEnabled = true;
  config.gyroSensitivity = 0.001f;
  config.gyroSmoothing = 1.0f;
  config.motionPitchGyro = ds5_demo_parse_motion_axis("z");
  config.motionYawGyro = ds5_demo_parse_motion_axis("y");
  config.motionRollGyro = ds5_demo_parse_motion_axis("y");
  config.motionPitchAccel = ds5_demo_parse_motion_axis("-x");
  config.motionRollAccel = ds5_demo_parse_motion_axis("z");

  ds5_state state{};
  state.gyro_x = -200;
  state.gyro_y = -300;
  state.gyro_z = 400;
  state.accel_y = 8000;
  state.accel_z = 1000;

  ShipMotionControl motion{};
  motion.updateAttitude(state, config);
  state.accel_x = -500;
  state.accel_z = 1500;
  ShipInput input = motion.updateAttitude(state, config);
  assert(input.pitch > 0.0f);
  assert(input.yaw > 0.0f);
  assert(input.roll > 0.0f);
}

static void test_motion_calibrates_static_gyro_bias() {
  ShipControlConfig config{};
  config.motionControlEnabled = true;
  config.gyroSensitivity = 0.001f;
  config.gyroSmoothing = 1.0f;
  config.motionInputDeadzone = 0.01f;
  config.gyroCalibrationTime = 0.2f;
  config.gyroAutoCalibrationTime = 0.2f;
  config.gyroStillnessGyroDelta = 4.0f;
  config.gyroStillnessAccelDelta = 20.0f;

  ds5_state state{};
  state.gyro_x = 30;
  state.gyro_y = -24;
  state.gyro_z = 18;
  state.accel_y = 8000;
  state.accel_z = 1200;

  ShipMotionControl motion{};
  for (int i = 0; i < 20; ++i) {
    motion.updateAttitude(state, config, 0.02f);
  }
  ShipInput calibrated = motion.updateAttitude(state, config, 0.02f);
  assert(std::fabs(motion.gyroBiasX - 30.0f) < 0.1f);
  assert(std::fabs(motion.gyroBiasY + 24.0f) < 0.1f);
  assert(std::fabs(motion.gyroBiasZ - 18.0f) < 0.1f);
  assert(calibrated.pitch == 0.0f);
  assert(calibrated.yaw == 0.0f);
  assert(calibrated.roll == 0.0f);
}

int main() {
  try {
    run_test("abi_structs_are_versioned", test_abi_structs_are_versioned);
    run_test("public_helpers_report_version_and_results", test_public_helpers_report_version_and_results);
    run_test("public_trigger_builders", test_public_trigger_builders);
    run_test("rumble_sampling", test_rumble_sampling);
    run_test("rumble_playback", test_rumble_playback);
    run_test("rumble_errors", test_rumble_errors);
    run_test("usb_feedback_frame", test_usb_feedback_frame);
    run_test("feedback_frame_errors_preserve_state", test_feedback_frame_errors_preserve_state);
    run_test("public_struct_version_is_enforced", test_public_struct_version_is_enforced);
    run_test("poll_timeout_validates_arguments", test_poll_timeout_validates_arguments);
    run_test("reset_feedback_clears_cached_output_before_transport_check", test_reset_feedback_clears_cached_output_before_transport_check);
    run_test("reset_feedback_rejects_null_device", test_reset_feedback_rejects_null_device);
    run_test("reset_feedback_output_encoding_is_clear", test_reset_feedback_output_encoding_is_clear);
    run_test("capabilities_for_usb_are_full_featured", test_capabilities_for_usb_are_full_featured);
    run_test("capabilities_for_bluetooth_are_reduced", test_capabilities_for_bluetooth_are_reduced);
    run_test("usb_input_report_parser", test_usb_input_report_parser);
    run_test("usb_battery_status", test_usb_battery_status);
    run_test("usb_poll_reads_one_queued_report_at_a_time", test_usb_poll_reads_one_queued_report_at_a_time);
    run_test("usb_event_dispatch", test_usb_event_dispatch);
    run_test("usb_session_selection", test_usb_session_selection);
    run_test("usb_discovery_open_race", test_usb_discovery_open_race);
    run_test("usb_session_disconnect", test_usb_session_disconnect);
    run_test("bluetooth_short_input_report_parser", test_bluetooth_short_input_report_parser);
    run_test("bluetooth_extended_input_report_parser", test_bluetooth_extended_input_report_parser);
    run_test("invalid_input_frames_preserve_state", test_invalid_input_frames_preserve_state);
    run_test("bluetooth_capabilities_follow_valid_input", test_bluetooth_capabilities_follow_valid_input);
    run_test("bluetooth_output_reports_are_rejected_before_io", test_bluetooth_output_reports_are_rejected_before_io);
    run_test("output_report_builder_light_rumble_trigger", test_output_report_builder_light_rumble_trigger);
    run_test("output_report_builder_encodes_all_public_trigger_modes", test_output_report_builder_encodes_all_public_trigger_modes);
    run_test("usb_independent_trigger_writes", test_usb_independent_trigger_writes);
    run_test("usb_trigger_validation", test_usb_trigger_validation);
    run_test("touchpad_parser_decodes_two_fingers", test_touchpad_parser_decodes_two_fingers);
    run_test("usb_gestures", test_usb_gestures);
    run_test("usb_swipes_after_hold", test_usb_swipes_after_hold);
    run_test("usb_orientation", test_usb_orientation);
    run_test("usb_tilt_correction", test_usb_tilt_correction);
    run_test("usb_gyro_calibration", test_usb_gyro_calibration);
    run_test("normalized_touch_coordinates", test_normalized_touch_coordinates);
    run_test("controller_microphone_startup", test_controller_microphone_startup);
    run_test("usb_headphones", test_usb_headphones);
    run_test("wav_pcm_loader_reads_commander_asset", test_wav_pcm_loader_reads_commander_asset);
    run_test("waveform_haptics", test_waveform_haptics);
    run_test("haptic_stream_blocks", test_haptic_stream_blocks);
    run_test("async_speaker", test_async_speaker);
    run_test("speaker_route_and_input_validation", test_speaker_route_and_input_validation);
    run_test("ship_controls_map_dualsense_state_and_move_forward", test_ship_controls_map_dualsense_state_and_move_forward);
    run_test("left_stick_right_strafes_ship_without_yawing", test_left_stick_right_strafes_ship_without_yawing);
    run_test("left_stick_down_moves_ship_backward", test_left_stick_down_moves_ship_backward);
    run_test("r2_only_fires_and_does_not_throttle_ship", test_r2_only_fires_and_does_not_throttle_ship);
    run_test("r2_light_bullet_threshold_uses_raw_trigger", test_r2_light_bullet_threshold_uses_raw_trigger);
    run_test("light_bullet_spawns_from_ship_nose", test_light_bullet_spawns_from_ship_nose);
    run_test("light_bullets_move_and_expire", test_light_bullets_move_and_expire);
    run_test("ship_moves_along_heading_not_pitch", test_ship_moves_along_heading_not_pitch);
    run_test("left_stick_forward_uses_view_pitch_for_vertical_flight", test_left_stick_forward_uses_view_pitch_for_vertical_flight);
    run_test("r2_thrust_uses_view_pitch_for_forward_flight", test_r2_thrust_uses_view_pitch_for_forward_flight);
    run_test("neutral_view_pitch_keeps_left_stick_level", test_neutral_view_pitch_keeps_left_stick_level);
    run_test("engine_flame_only_when_flying_forward", test_engine_flame_only_when_flying_forward);
    run_test("camera_recenters_behind_ship_when_moving_without_manual_camera", test_camera_recenters_behind_ship_when_moving_without_manual_camera);
    run_test("camera_follow_lags_behind_direct_ship_movement", test_camera_follow_lags_behind_direct_ship_movement);
    run_test("ship_feedback_increases_right_trigger_force_with_speed", test_ship_feedback_increases_right_trigger_force_with_speed);
    run_test("ship_feedback_uses_light_rumble_and_near_zero_idle", test_ship_feedback_uses_light_rumble_and_near_zero_idle);
    run_test("r2_boost_feedback_is_stronger_than_cruise", test_r2_boost_feedback_is_stronger_than_cruise);
    run_test("ship_feedback_increases_left_trigger_force_with_brake", test_ship_feedback_increases_left_trigger_force_with_brake);
    run_test("trigger_mode_cycles_and_changes_r2_behavior", test_trigger_mode_cycles_and_changes_r2_behavior);
    run_test("r2_auto_fire_trigger_uses_vibration_effect", test_r2_auto_fire_trigger_uses_vibration_effect);
    run_test("feedback_zones_detect_pose_and_change_feedback", test_feedback_zones_detect_pose_and_change_feedback);
    run_test("target_lock_selects_target_inside_angle_and_distance", test_target_lock_selects_target_inside_angle_and_distance);
    run_test("target_lock_filters_close_targets_outside_angle", test_target_lock_filters_close_targets_outside_angle);
    run_test("auto_follow_adds_assist_without_overriding_player", test_auto_follow_adds_assist_without_overriding_player);
    run_test("motion_control_roll_and_dodge_can_be_disabled", test_motion_control_roll_and_dodge_can_be_disabled);
    run_test("motion_axis_mapping_is_configurable", test_motion_axis_mapping_is_configurable);
    run_test("motion_calibrates_static_gyro_bias", test_motion_calibrates_static_gyro_bias);
  } catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 1;
  }

  std::cout << "dualsense_tests passed\n";
  return 0;
}
