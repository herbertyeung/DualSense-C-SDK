#include "core.h"
#include "report_parser.h"

#include <combaseapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
thread_local std::string g_last_error;
}

void ds5_set_last_error_message(const std::string& message) {
  g_last_error = message;
}

const char* ds5_get_last_error(void) {
  return g_last_error.empty() ? "DS5_OK" : g_last_error.c_str();
}

void ds5_get_version(uint32_t* major, uint32_t* minor, uint32_t* patch) {
  if (major) *major = DS5_VERSION_MAJOR;
  if (minor) *minor = DS5_VERSION_MINOR;
  if (patch) *patch = DS5_VERSION_PATCH;
}

const char* ds5_get_version_string(void) {
  return DS5_VERSION_STRING;
}

const char* ds5_result_to_string(ds5_result result) {
  switch (result) {
    case DS5_OK: return "DS5_OK";
    case DS5_E_INVALID_ARGUMENT: return "DS5_E_INVALID_ARGUMENT";
    case DS5_E_NOT_INITIALIZED: return "DS5_E_NOT_INITIALIZED";
    case DS5_E_NOT_FOUND: return "DS5_E_NOT_FOUND";
    case DS5_E_OPEN_FAILED: return "DS5_E_OPEN_FAILED";
    case DS5_E_IO: return "DS5_E_IO";
    case DS5_E_UNSUPPORTED_TRANSPORT: return "DS5_E_UNSUPPORTED_TRANSPORT";
    case DS5_E_DEVICE_CAPABILITY: return "DS5_E_DEVICE_CAPABILITY";
    case DS5_E_INSUFFICIENT_BUFFER: return "DS5_E_INSUFFICIENT_BUFFER";
    case DS5_E_AUDIO: return "DS5_E_AUDIO";
    case DS5_E_NOT_IMPLEMENTED: return "DS5_E_NOT_IMPLEMENTED";
    case DS5_E_TIMEOUT: return "DS5_E_TIMEOUT";
    default: return "DS5_E_UNKNOWN";
  }
}

void ds5_capabilities_init(ds5_capabilities* capabilities) {
  if (!capabilities) return;
  *capabilities = {};
  capabilities->size = sizeof(*capabilities);
  capabilities->version = DS5_STRUCT_VERSION;
}

void ds5_device_info_init(ds5_device_info* info) {
  if (!info) return;
  *info = {};
  info->size = sizeof(*info);
  info->version = DS5_STRUCT_VERSION;
  ds5_capabilities_init(&info->capabilities);
}

void ds5_state_init(ds5_state* state) {
  if (!state) return;
  *state = {};
  state->size = sizeof(*state);
  state->version = DS5_STRUCT_VERSION;
  state->dpad = DS5_DPAD_NONE;
}

namespace {
using Vector3 = std::array<float, 3>;
using Quaternion = std::array<float, 4>;
constexpr uint32_t ticks_per_ms = 3000;

ds5_result usb_timestamp(ds5_device* device, const ds5_state* state, uint32_t& ticks) {
  if (!device || !state || !ds5_validate_struct(state->size, state->version, sizeof(ds5_state))) {
    ds5_set_last_error_message("Expected a device and initialized input snapshot");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB || state->transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Expected a USB controller and USB input");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  if (state->raw_report_size != 64 || state->raw_report[0] != 1) {
    ds5_set_last_error_message("Missing USB input report for sensor timing");
    return DS5_E_INVALID_ARGUMENT;
  }
  std::memcpy(&ticks, state->raw_report + 28, sizeof(ticks));
  return DS5_OK;
}

Vector3 cross(const Vector3& left, const Vector3& right) {
  return {left[1]*right[2] - left[2]*right[1], left[2]*right[0] - left[0]*right[2],
          left[0]*right[1] - left[1]*right[0]};
}

Vector3 rotate(const Quaternion& rotation, Vector3 vector, bool inverse) {
  const Vector3 axis{rotation[1], rotation[2], rotation[3]};
  const auto first = cross(axis, vector);
  const auto second = cross(axis, first);
  const float scalar = inverse ? -rotation[0] : rotation[0];
  for (int i = 0; i < 3; ++i) vector[i] += 2 * (scalar * first[i] + second[i]);
  return vector;
}

Vector3 tilt_error(ds5_motion& motion, const ds5_state& state) {
  Vector3 measured{float(state.accel_x), float(state.accel_y), float(state.accel_z)};
  const float length = std::hypot(measured[0], measured[1], measured[2]);
  // Ignore strong linear acceleration. The nominal stationary reading is 8192 counts.
  if (length < 0.9f * 8192 || length > 1.1f * 8192) return {};
  for (float& component : measured) component /= length;
  if (motion.gravity == Vector3{}) {
    motion.gravity = rotate(motion.rotation, measured, false);
    return {};
  }
  return cross(measured, rotate(motion.rotation, motion.gravity, true));
}

void integrate(Quaternion& rotation, const Vector3& rate, float seconds) {
  const float speed = std::hypot(rate[0], rate[1], rate[2]);
  if (!speed) return;
  const float half_angle = speed * seconds * 0.5f;
  const float scalar = std::cos(half_angle);
  const float scale = std::sin(half_angle) / speed;
  const auto [w, x, y, z] = rotation;
  const auto [rx, ry, rz] = rate;
  rotation = {w * scalar - scale * (x*rx + y*ry + z*rz),
              x * scalar + scale * (w*rx + y*rz - z*ry),
              y * scalar + scale * (w*ry + z*rx - x*rz),
              z * scalar + scale * (w*rz + x*ry - y*rx)};
  float norm = 0;
  for (float component : rotation) norm += component * component;
  const float inverse = 1.0f / std::sqrt(norm);
  for (float& component : rotation) component *= inverse;
}
}  // namespace

ds5_result ds5_get_orientation(ds5_device* device, const ds5_state* state,
                               float* w, float* x, float* y, float* z) {
  if (!w || !x || !y || !z) {
    ds5_set_last_error_message("Orientation requires four quaternion outputs");
    return DS5_E_INVALID_ARGUMENT;
  }
  uint32_t ticks = 0;
  const auto valid = usb_timestamp(device, state, ticks);
  if (valid != DS5_OK) return valid;
  Vector3 rate{};
  const auto result = ds5_get_gyro_dps(device, state, &rate[0], &rate[1], &rate[2]);
  if (result != DS5_OK) return result;
  std::lock_guard<std::mutex> lock(device->motion_mutex);
  auto& motion = device->motion;
  const uint32_t elapsed = ticks - motion.ticks;
  if (!motion.initialized || elapsed) {
    const auto error = tilt_error(motion, *state);
    if (motion.initialized && elapsed <= 100 * ticks_per_ms) {
      constexpr float radians_per_degree = 0.01745329252f;
      for (int i = 0; i < 3; ++i) rate[i] = rate[i] * radians_per_degree + 2.0f * error[i];
      integrate(motion.rotation, rate, float(elapsed) / (1000 * ticks_per_ms));
    }
    motion.initialized = true;
    motion.ticks = ticks;
  }
  *w = motion.rotation[0];
  *x = motion.rotation[1];
  *y = motion.rotation[2];
  *z = motion.rotation[3];
  return DS5_OK;
}

void ds5_reset_orientation(ds5_device* device) {
  if (!device) return;
  std::lock_guard<std::mutex> lock(device->motion_mutex);
  device->motion = {};
}

namespace {
ds5_gesture track_swipe(ds5_touch_tracker& touch, const ds5_touch_point& finger) {
  const int dx = finger.x - touch.anchor.x;
  const int dy = finger.y - touch.anchor.y;
  const auto horizontal = dx < 0 ? DS5_GESTURE_SWIPE_LEFT : DS5_GESTURE_SWIPE_RIGHT;
  const auto vertical = dy < 0 ? DS5_GESTURE_SWIPE_UP : DS5_GESTURE_SWIPE_DOWN;
  const auto direction = std::abs(dx) > std::abs(dy) ? horizontal : vertical;
  // Follow the leading edge so a reversal is measured from the turn, not the initial contact.
  if (direction == touch.previous) {
    touch.anchor = finger;
    return DS5_GESTURE_NONE;
  }
  if (std::max(std::abs(dx), std::abs(dy)) < 240) return DS5_GESTURE_NONE;
  touch.anchor = finger;
  touch.previous = direction;
  return direction;
}

ds5_gesture track_gesture(ds5_touch_tracker& touch, const ds5_touch_point* points, uint32_t ticks) {
  if (touch.initialized && ticks == touch.ticks) return DS5_GESTURE_NONE;
  const bool gap = touch.tracking && ticks - touch.ticks > 100 * ticks_per_ms;
  touch.initialized = true;
  touch.ticks = ticks;
  const auto& finger = points[0].active ? points[0] : points[1];
  const uint32_t elapsed = ticks - touch.start;
  if (gap || (points[0].active && points[1].active) ||
      (touch.tracking && finger.active && finger.id != touch.first.id)) {
    touch.suppressed = true;
  }
  if (!finger.active) {
    const bool tap = touch.tracking && !touch.suppressed && !touch.moved && elapsed <= 250 * ticks_per_ms;
    touch.tracking = touch.suppressed = false;
    return tap ? DS5_GESTURE_TAP : DS5_GESTURE_NONE;
  }
  if (touch.suppressed) return DS5_GESTURE_NONE;
  if (!touch.tracking) {
    touch.first = finger;
    touch.anchor = finger;
    touch.previous = DS5_GESTURE_NONE;
    touch.start = ticks;
    touch.tracking = true;
    touch.moved = false;
    return DS5_GESTURE_NONE;
  }
  const int dx = finger.x - touch.first.x;
  const int dy = finger.y - touch.first.y;
  if (std::hypot(dx, dy) > 64) touch.moved = true;
  if (touch.moved) return track_swipe(touch, finger);
  if (touch.previous == DS5_GESTURE_NONE && elapsed >= 500 * ticks_per_ms) {
    touch.previous = DS5_GESTURE_HOLD;
    touch.anchor = finger;
    return DS5_GESTURE_HOLD;
  }
  return DS5_GESTURE_NONE;
}
}  // namespace

ds5_result ds5_get_gesture(ds5_device* device, const ds5_state* state, ds5_gesture* gesture) {
  if (!gesture) {
    ds5_set_last_error_message("Gesture detection requires an output");
    return DS5_E_INVALID_ARGUMENT;
  }
  *gesture = DS5_GESTURE_NONE;
  uint32_t ticks = 0;
  const auto valid = usb_timestamp(device, state, ticks);
  if (valid != DS5_OK) return valid;
  std::lock_guard<std::mutex> lock(device->motion_mutex);
  *gesture = track_gesture(device->gestures, state->touch, ticks);
  return DS5_OK;
}

int ds5_touch_coordinates(const ds5_touch_point* point, float* x, float* y) {
  if (!point || !x || !y || !point->active) return 0;
  *x = std::min(point->x / 1919.0f, 1.0f);
  *y = std::min(point->y / 1079.0f, 1.0f);
  return 1;
}

void ds5_audio_endpoint_init(ds5_audio_endpoint* endpoint) {
  if (!endpoint) return;
  *endpoint = {};
  endpoint->size = sizeof(*endpoint);
  endpoint->version = DS5_STRUCT_VERSION;
}

void ds5_audio_format_init(ds5_audio_format* format, uint32_t sample_rate, uint16_t channels, uint16_t bits_per_sample) {
  if (!format) return;
  *format = {};
  format->size = sizeof(*format);
  format->version = DS5_STRUCT_VERSION;
  format->sample_rate = sample_rate ? sample_rate : 48000u;
  format->channels = channels ? channels : 2u;
  format->bits_per_sample = bits_per_sample ? bits_per_sample : 16u;
}

void ds5_trigger_effect_init(ds5_trigger_effect* effect) {
  ds5_trigger_effect_off(effect);
}

void ds5_trigger_effect_off(ds5_trigger_effect* effect) {
  if (!effect) return;
  *effect = {};
  effect->mode = DS5_TRIGGER_EFFECT_OFF;
}

void ds5_trigger_effect_constant_resistance(ds5_trigger_effect* effect, uint8_t start_position, uint8_t force) {
  ds5_trigger_effect_off(effect);
  if (!effect) return;
  effect->mode = DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE;
  effect->start_position = start_position;
  effect->force = force;
}

void ds5_trigger_effect_section_resistance(ds5_trigger_effect* effect, uint8_t start_position, uint8_t end_position, uint8_t force) {
  ds5_trigger_effect_off(effect);
  if (!effect) return;
  effect->mode = DS5_TRIGGER_EFFECT_SECTION_RESISTANCE;
  effect->start_position = start_position;
  effect->end_position = end_position;
  effect->force = force;
}

void ds5_trigger_effect_weapon(ds5_trigger_effect* effect, uint8_t start_position, uint8_t end_position, uint8_t force) {
  ds5_trigger_effect_off(effect);
  if (!effect) return;
  effect->mode = DS5_TRIGGER_EFFECT_WEAPON;
  effect->start_position = start_position;
  effect->end_position = end_position;
  effect->force = force;
}

void ds5_trigger_effect_vibration(ds5_trigger_effect* effect, uint8_t start_position, uint8_t end_position, uint8_t force, uint8_t frequency) {
  ds5_trigger_effect_off(effect);
  if (!effect) return;
  effect->mode = DS5_TRIGGER_EFFECT_VIBRATION;
  effect->start_position = start_position;
  effect->end_position = end_position;
  effect->force = force;
  effect->frequency = frequency;
}

void ds5_log(ds5_context* context, int level, const std::string& message) {
  if (context && context->log_callback) {
    context->log_callback(level, message.c_str(), context->log_user_data);
  }
}

std::string ds5_wide_to_utf8(const wchar_t* value) {
  if (!value) {
    return {};
  }
  const int required = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
  if (required <= 1) {
    return {};
  }
  std::string result(static_cast<size_t>(required - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value, -1, &result[0], required, nullptr, nullptr);
  return result;
}

std::wstring ds5_utf8_to_wide(const char* value) {
  if (!value) {
    return {};
  }
  const int required = MultiByteToWideChar(CP_UTF8, 0, value, -1, nullptr, 0);
  if (required <= 1) {
    return {};
  }
  std::wstring result(static_cast<size_t>(required - 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value, -1, &result[0], required);
  return result;
}

bool ds5_validate_struct(uint32_t size, uint32_t version, uint32_t minimum_size) {
  return size >= minimum_size && version == DS5_STRUCT_VERSION;
}

ds5_result ds5_init(ds5_context** context) {
  if (!context) {
    ds5_set_last_error_message("ds5_init requires a context output pointer");
    return DS5_E_INVALID_ARGUMENT;
  }
  *context = new ds5_context();
  ds5_set_last_error_message({});
  return DS5_OK;
}

void ds5_shutdown(ds5_context* context) {
  delete context;
}

void ds5_set_log_callback(ds5_context* context, ds5_log_callback callback, void* user_data) {
  if (!context) {
    return;
  }
  std::lock_guard<std::mutex> lock(context->mutex);
  context->log_callback = callback;
  context->log_user_data = user_data;
}

ds5_result ds5_get_capabilities(ds5_device* device, ds5_capabilities* capabilities) {
  if (!device || !capabilities || !ds5_validate_struct(capabilities->size, capabilities->version, sizeof(ds5_capabilities))) {
    ds5_set_last_error_message("ds5_get_capabilities received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }
  const uint8_t report_id = device->last_input_report_id.load(std::memory_order_relaxed);
  *capabilities = ds5_internal_capabilities_for_transport(device->info.transport, report_id);
  return DS5_OK;
}

void ds5_close(ds5_device* device) {
  if (!device) {
    return;
  }
  ds5_stop_speaker(device);
  ds5_stop_haptics(device);
  {
    std::lock_guard<std::mutex> lock(device->input_mutex);
    if (device->input_read_pending) {
      CancelIoEx(device->handle, &device->input_overlapped);
      DWORD ignored = 0;
      GetOverlappedResult(device->handle, &device->input_overlapped, &ignored, TRUE);
      device->input_read_pending = false;
    }
    if (device->input_event) {
      CloseHandle(device->input_event);
      device->input_event = nullptr;
    }
  }
  if (device->handle != INVALID_HANDLE_VALUE) {
    CloseHandle(device->handle);
  }
  delete device;
}
