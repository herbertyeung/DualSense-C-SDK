/*
  File: core.h
  Author: Herbert Yeung
  Purpose: Internal context, device, error, and shared utility declarations.
*/

#ifndef DS5_CORE_H
#define DS5_CORE_H

#include <Windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <dualsense/dualsense.h>

#include "output_report.h"

struct ds5_context {
  ds5_log_callback log_callback = nullptr;
  void* log_user_data = nullptr;
  std::mutex mutex;
};

struct ds5_playback {
  std::mutex mutex;
  std::thread worker;
  std::atomic<bool> cancel{false};
  std::atomic<bool> running{false};
  ds5_result result = DS5_OK;
  std::string error;
};

struct ds5_motion {
  bool initialized = false;
  uint32_t ticks = 0;
  std::array<float, 4> rotation{1, 0, 0, 0};
  std::array<float, 3> gravity{};
};

struct ds5_touch_tracker {
  bool initialized = false;
  bool tracking = false;
  bool suppressed = false;
  bool moved = false;
  uint32_t ticks = 0;
  uint32_t start = 0;
  ds5_touch_point first{};
  ds5_touch_point anchor{};
  ds5_gesture previous = DS5_GESTURE_NONE;
};

// Lock order: device output mutex, then effect mutex. Submission only takes
// the latter, which is never held over HID I/O or a thread join.
struct ds5_rumble_player {
  std::mutex mutex;
  std::condition_variable changed;
  std::thread worker;
  std::chrono::steady_clock::time_point start{};
  std::array<ds5_rumble_keyframe, DS5_MAX_RUMBLE_KEYFRAMES> frames{};
  uint32_t count = 0;
  uint64_t generation = 0;
  bool pulse_pending = false;
  ds5_result result = DS5_OK;
  bool shutdown = false;
};

struct ds5_device {
  ds5_context* context = nullptr;
  HANDLE handle = INVALID_HANDLE_VALUE;
  ds5_device_info info{};
  ds5_output_state output{};
  ds5_playback speaker;
  std::atomic<int> jack_flags{-1};
  std::mutex audio_route;
  ds5_playback haptics;
  ds5_rumble_player effects;
  std::mutex mutex;
  std::mutex input_mutex;
  std::mutex calibration_mutex;
  std::mutex motion_mutex;
  ds5_motion motion;
  ds5_touch_tracker gestures;
  std::atomic_flag dispatching = ATOMIC_FLAG_INIT;
  bool input_failed = false;
  uint32_t previous_buttons = 0;
  std::array<float, 3> gyro_scale{};
  // Capability queries must not wait for a blocking input read.
  std::atomic<uint8_t> last_input_report_id{0};
  HANDLE input_event = nullptr;
  OVERLAPPED input_overlapped{};
  uint8_t input_buffer[DS5_RAW_REPORT_MAX]{};
  DWORD input_read_size = 0;
  bool input_read_pending = false;
};

ds5_rumble_keyframe ds5_sample_rumble(const ds5_rumble_keyframe* frames, uint32_t count, uint32_t elapsed);
void ds5_shutdown_effects(ds5_device* device);
uint64_t ds5_cancel_effect_locked(ds5_device* device, std::optional<uint64_t> expected = {});
ds5_result ds5_write_rumble_locked(ds5_device* device, uint8_t left, uint8_t right);

struct ds5_usb_session {
  ds5_context* context = nullptr;
  ds5_device_info selected{};
  ds5_device* device = nullptr;
  std::atomic_flag dispatching = ATOMIC_FLAG_INIT;
  std::chrono::steady_clock::time_point next_scan{};
};

bool ds5_matches_usb(const ds5_device_info& selected, const ds5_device_info& candidate);
ds5_result ds5_open_usb_candidates(ds5_usb_session& session, const ds5_device_info* devices,
                                    uint32_t count, decltype(&ds5_open) open_device);

enum class ds5_audio_target { speaker, headphones, haptics };
struct ds5_haptic_source {
  ds5_haptics_callback callback = nullptr;
  void* user = nullptr;
  static constexpr uint32_t block_frames = 480;
  ds5_result render(uint8_t* output, bool floating, uint32_t& frames) const;
};
void ds5_fill_controller_pcm(ds5_audio_target target, const int16_t* samples, uint32_t frames, int16_t* quad);
void ds5_set_last_error_message(const std::string& message);
void ds5_log(ds5_context* context, int level, const std::string& message);
std::string ds5_wide_to_utf8(const wchar_t* value);
std::wstring ds5_utf8_to_wide(const char* value);
bool ds5_validate_struct(uint32_t size, uint32_t version, uint32_t minimum_size);

#endif
