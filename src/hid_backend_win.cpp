#include "core.h"

#include <hidsdi.h>
#include <setupapi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "report_parser.h"

namespace {

constexpr uint16_t kSonyVid = 0x054c;
constexpr uint16_t kDualSensePid = 0x0ce6;
constexpr uint16_t kDualSenseEdgePid = 0x0df2;

bool is_supported_pid(uint16_t pid) {
  return pid == kDualSensePid || pid == kDualSenseEdgePid;
}

bool load_gyro_scale(ds5_device* device) {
  PHIDP_PREPARSED_DATA descriptor = nullptr;
  if (!HidD_GetPreparsedData(device->handle, &descriptor)) return false;
  HIDP_CAPS caps{};
  const auto status = HidP_GetCaps(descriptor, &caps);
  HidD_FreePreparsedData(descriptor);
  if (status != HIDP_STATUS_SUCCESS || caps.FeatureReportByteLength < kCalibrationReportSize) return false;
  // Windows expects the maximum feature size, even for the shorter calibration report.
  std::vector<uint8_t> report(caps.FeatureReportByteLength);
  report[0] = 0x05;
  if (!HidD_GetFeature(device->handle, report.data(), caps.FeatureReportByteLength)) return false;
  return ds5_internal_gyro_scale(report.data(), report.size(), device->gyro_scale);
}

std::string lower_copy(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

ds5_transport transport_from_path(const std::string& path) {
  const std::string lowered = lower_copy(path);
  if (lowered.find("bth") != std::string::npos || lowered.find("bluetooth") != std::string::npos) {
    return DS5_TRANSPORT_BLUETOOTH;
  }
  if (lowered.find("usb") != std::string::npos || lowered.find("vid_054c") != std::string::npos) {
    return DS5_TRANSPORT_USB;
  }
  return DS5_TRANSPORT_UNKNOWN;
}

void copy_string(char* target, size_t target_size, const std::string& source) {
  if (!target || target_size == 0u) {
    return;
  }
  std::memset(target, 0, target_size);
  const size_t count = std::min(target_size - 1u, source.size());
  std::memcpy(target, source.data(), count);
}

std::string product_string(HANDLE handle) {
  wchar_t buffer[DS5_MAX_NAME]{};
  if (HidD_GetProductString(handle, buffer, sizeof(buffer))) {
    return ds5_wide_to_utf8(buffer);
  }
  return "DualSense Wireless Controller";
}

std::string serial_string(HANDLE handle) {
  wchar_t buffer[DS5_MAX_NAME]{};
  if (HidD_GetSerialNumberString(handle, buffer, sizeof(buffer))) {
    return ds5_wide_to_utf8(buffer);
  }
  return {};
}

ds5_result write_report(HANDLE handle, const uint8_t* bytes, uint32_t size) {
  OVERLAPPED overlapped{};
  overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!overlapped.hEvent) {
    ds5_set_last_error_message("Failed to create DualSense output event");
    return DS5_E_IO;
  }

  DWORD written = 0;
  BOOL ok = WriteFile(handle, bytes, size, &written, &overlapped);
  if (!ok && GetLastError() == ERROR_IO_PENDING) {
    ok = GetOverlappedResult(handle, &overlapped, &written, TRUE);
  }
  CloseHandle(overlapped.hEvent);

  if (!ok || written != size) {
    ds5_set_last_error_message("Failed to write DualSense output report");
    return DS5_E_IO;
  }
  return DS5_OK;
}

ds5_result start_input_read(ds5_device* device) {
  if (!device || !device->input_event) {
    ds5_set_last_error_message("DualSense input event is not initialized");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->input_read_pending) {
    return DS5_OK;
  }

  ResetEvent(device->input_event);
  std::memset(device->input_buffer, 0, sizeof(device->input_buffer));
  std::memset(&device->input_overlapped, 0, sizeof(device->input_overlapped));
  device->input_overlapped.hEvent = device->input_event;
  device->input_read_size = 0;

  DWORD read = 0;
  // Windows can return two queued USB frames in a 128-byte read when polling at game frame rates.
  const DWORD capacity = device->info.transport == DS5_TRANSPORT_USB ? kUsbReportSize : DS5_RAW_REPORT_MAX;
  BOOL ok = ReadFile(device->handle, device->input_buffer, capacity, &read, &device->input_overlapped);
  if (ok) {
    device->input_read_size = read;
    return DS5_OK;
  }

  if (GetLastError() == ERROR_IO_PENDING) {
    device->input_read_pending = true;
    return DS5_OK;
  }

  ds5_set_last_error_message("Failed to start DualSense input report read");
  return DS5_E_IO;
}

ds5_result finish_input_read(ds5_device* device, uint32_t timeout_ms, const uint8_t** bytes, DWORD* read) {
  if (!device || !bytes || !read) {
    ds5_set_last_error_message("Invalid DualSense input read state");
    return DS5_E_INVALID_ARGUMENT;
  }

  ds5_result result = start_input_read(device);
  if (result != DS5_OK) {
    return result;
  }

  if (device->input_read_pending) {
    const DWORD wait = WaitForSingleObject(device->input_event, timeout_ms);
    if (wait == WAIT_TIMEOUT) {
      ds5_set_last_error_message("Timed out waiting for DualSense input report");
      return DS5_E_TIMEOUT;
    }
    if (wait != WAIT_OBJECT_0) {
      ds5_set_last_error_message("Failed while waiting for DualSense input report");
      return DS5_E_IO;
    }
    DWORD completed = 0;
    if (!GetOverlappedResult(device->handle, &device->input_overlapped, &completed, FALSE)) {
      device->input_read_pending = false;
      device->input_read_size = 0;
      ds5_set_last_error_message("Failed to complete DualSense input report read");
      return DS5_E_IO;
    }
    device->input_read_size = completed;
    device->input_read_pending = false;
  }

  if (device->input_read_size == 0u) {
    ds5_set_last_error_message("Failed to read DualSense input report");
    return DS5_E_IO;
  }

  *bytes = device->input_buffer;
  *read = device->input_read_size;
  device->input_read_size = 0;
  return DS5_OK;
}

}  // namespace

ds5_result ds5_enumerate(ds5_context* context, ds5_device_info* devices, uint32_t capacity, uint32_t* count) {
  if (!context || !count) {
    ds5_set_last_error_message("ds5_enumerate received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }

  GUID hid_guid{};
  HidD_GetHidGuid(&hid_guid);

  HDEVINFO device_info_set = SetupDiGetClassDevsW(&hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (device_info_set == INVALID_HANDLE_VALUE) {
    ds5_set_last_error_message("SetupDiGetClassDevsW failed");
    return DS5_E_IO;
  }

  std::vector<ds5_device_info> found;
  SP_DEVICE_INTERFACE_DATA interface_data{};
  interface_data.cbSize = sizeof(interface_data);

  for (DWORD index = 0; SetupDiEnumDeviceInterfaces(device_info_set, nullptr, &hid_guid, index, &interface_data); ++index) {
    DWORD required_size = 0;
    SetupDiGetDeviceInterfaceDetailW(device_info_set, &interface_data, nullptr, 0, &required_size, nullptr);
    if (required_size == 0) {
      continue;
    }

    std::vector<uint8_t> detail_buffer(required_size);
    auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail_buffer.data());
    detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
    if (!SetupDiGetDeviceInterfaceDetailW(device_info_set, &interface_data, detail, required_size, nullptr, nullptr)) {
      continue;
    }

    const std::string path = ds5_wide_to_utf8(detail->DevicePath);
    HANDLE handle = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
      continue;
    }

    HIDD_ATTRIBUTES attributes{};
    attributes.Size = sizeof(attributes);
    const bool attributes_ok = HidD_GetAttributes(handle, &attributes) != FALSE;
    if (attributes_ok && attributes.VendorID == kSonyVid && is_supported_pid(attributes.ProductID)) {
      ds5_device_info info{};
      ds5_device_info_init(&info);
      info.vendor_id = attributes.VendorID;
      info.product_id = attributes.ProductID;
      info.transport = transport_from_path(path);
      info.capabilities = ds5_internal_capabilities_for_transport(info.transport);
      copy_string(info.path, sizeof(info.path), path);
      copy_string(info.product, sizeof(info.product), product_string(handle));
      copy_string(info.serial, sizeof(info.serial), serial_string(handle));
      found.push_back(info);
    }
    CloseHandle(handle);
  }

  SetupDiDestroyDeviceInfoList(device_info_set);

  *count = static_cast<uint32_t>(found.size());
  if (!devices || capacity < found.size()) {
    return found.empty() ? DS5_OK : DS5_E_INSUFFICIENT_BUFFER;
  }

  for (size_t i = 0; i < found.size(); ++i) {
    if (!ds5_validate_struct(devices[i].size, devices[i].version, sizeof(ds5_device_info))) {
      ds5_set_last_error_message("ds5_enumerate received an uninitialized ds5_device_info entry");
      return DS5_E_INVALID_ARGUMENT;
    }
    devices[i] = found[i];
  }
  return DS5_OK;
}

ds5_result ds5_open(ds5_context* context, const ds5_device_info* info, ds5_device** device) {
  if (!context || !info || !device || !ds5_validate_struct(info->size, info->version, sizeof(ds5_device_info))) {
    ds5_set_last_error_message("ds5_open received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (info->transport == DS5_TRANSPORT_UNKNOWN) {
    ds5_set_last_error_message("Cannot open DualSense device with unknown transport");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }

  const std::wstring path = ds5_utf8_to_wide(info->path);
  HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
  if (handle == INVALID_HANDLE_VALUE && info->transport == DS5_TRANSPORT_BLUETOOTH) {
    // Bluetooth output reports need a transport-specific packet format. Open read-only
    // when Windows refuses write access so input polling still works.
    handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
  }
  if (handle == INVALID_HANDLE_VALUE) {
    ds5_set_last_error_message("Failed to open DualSense HID device");
    return DS5_E_OPEN_FAILED;
  }

  auto* opened = new ds5_device();
  opened->context = context;
  opened->handle = handle;
  opened->info = *info;
  opened->input_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!opened->input_event) {
    CloseHandle(handle);
    delete opened;
    ds5_set_last_error_message("Failed to create DualSense input event");
    return DS5_E_IO;
  }
  *device = opened;
  return DS5_OK;
}

ds5_result ds5_poll_state(ds5_device* device, ds5_state* state) {
  return ds5_poll_state_timeout(device, INFINITE, state);
}

ds5_result ds5_poll_state_timeout(ds5_device* device, uint32_t timeout_ms, ds5_state* state) {
  if (!device || !state || !ds5_validate_struct(state->size, state->version, sizeof(ds5_state))) {
    ds5_set_last_error_message("ds5_poll_state_timeout received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }

  const uint8_t* buffer = nullptr;
  DWORD read = 0;
  std::unique_lock<std::mutex> lock(device->input_mutex, std::defer_lock);
  if (timeout_ms == 0u) {
    if (!lock.try_lock()) {
      ds5_set_last_error_message("DualSense input read is already pending on another thread");
      return DS5_E_TIMEOUT;
    }
  } else {
    lock.lock();
  }
  ds5_result result = finish_input_read(device, timeout_ms, &buffer, &read);
  device->input_failed = result == DS5_E_IO;
  if (result != DS5_OK) {
    return result;
  }
  result = ds5_internal_parse_input_report(buffer, read, device->info.transport, state);
  if (result != DS5_OK) {
    ds5_set_last_error_message(result == DS5_E_IO ? "DualSense Bluetooth input CRC mismatch"
                                                 : "Unexpected DualSense input report ID or length");
    return DS5_E_IO;
  }
  device->last_input_report_id.store(buffer[0], std::memory_order_relaxed);
  if (device->info.transport == DS5_TRANSPORT_USB) {
    device->jack_flags = buffer[54] & (DS5_JACK_HEADPHONES | DS5_JACK_MICROPHONE | DS5_JACK_MIC_MUTED);
  }
  return DS5_OK;
}

ds5_result ds5_get_jack_status(ds5_device* device, uint32_t* flags) {
  if (!device || !flags) {
    ds5_set_last_error_message("Jack status requires a device and flags output");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Jack status requires USB");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  const int status = device->jack_flags.load();
  if (status < 0) {
    ds5_set_last_error_message("Poll a USB input report before checking the headphone jack");
    return DS5_E_NOT_INITIALIZED;
  }
  *flags = static_cast<uint32_t>(status);
  return DS5_OK;
}

ds5_result ds5_try_poll_state(ds5_device* device, ds5_state* state) {
  return ds5_poll_state_timeout(device, 0u, state);
}

ds5_result ds5_get_gyro_dps(ds5_device* device, const ds5_state* state, float* x, float* y, float* z) {
  if (!device || !state || !x || !y || !z || !ds5_validate_struct(state->size, state->version, sizeof(ds5_state))) {
    ds5_set_last_error_message("Gyroscope conversion requires a device, a valid state and three outputs");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB || state->transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Gyroscope calibration requires a USB device and USB input");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  std::lock_guard<std::mutex> lock(device->calibration_mutex);
  if (device->gyro_scale[0] == 0.0f && !load_gyro_scale(device)) {
    ds5_set_last_error_message("Cannot read valid DualSense gyroscope calibration");
    return DS5_E_IO;
  }
  *x = state->gyro_x * device->gyro_scale[0];
  *y = state->gyro_y * device->gyro_scale[1];
  *z = state->gyro_z * device->gyro_scale[2];
  return DS5_OK;
}

static ds5_result ds5_write_current_output(ds5_device* device, ds5_output_update update = ds5_output_update::non_trigger,
                                           const uint8_t* curve = nullptr) {
  if (!device) {
    ds5_set_last_error_message("Output write received null device");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Output reports are implemented for USB DualSense transport only");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  if (device->haptics.running) {
    if (update == ds5_output_update::all) update = ds5_output_update::all_except_rumble;
    if (update == ds5_output_update::rumble) update = ds5_output_update::non_trigger;
  }
  const auto report = ds5_internal_build_usb_output_report(&device->output, update, curve);
  return write_report(device->handle, report.bytes, report.size);
}

ds5_result ds5_set_lightbar(ds5_device* device, uint8_t r, uint8_t g, uint8_t b) {
  if (!device) return DS5_E_INVALID_ARGUMENT;
  std::lock_guard<std::mutex> lock(device->mutex);
  device->output.lightbar_r = r;
  device->output.lightbar_g = g;
  device->output.lightbar_b = b;
  return ds5_write_current_output(device);
}

ds5_result ds5_set_player_leds(ds5_device* device, uint8_t mask) {
  if (!device) return DS5_E_INVALID_ARGUMENT;
  std::lock_guard<std::mutex> lock(device->mutex);
  device->output.player_leds = mask;
  return ds5_write_current_output(device);
}

ds5_result ds5_set_mic_led(ds5_device* device, ds5_mic_led mode) {
  if (!device) return DS5_E_INVALID_ARGUMENT;
  std::lock_guard<std::mutex> lock(device->mutex);
  device->output.mic_led = mode;
  return ds5_write_current_output(device);
}

static bool rumble_conflicts(const ds5_device* device, uint8_t left, uint8_t right) {
  if ((left || right) && device->haptics.running) {
    ds5_set_last_error_message("Stop waveform haptics before starting classic rumble");
    return true;
  }
  return false;
}

ds5_result ds5_write_rumble_locked(ds5_device* device, uint8_t left, uint8_t right) {
  device->output.left_rumble = left;
  device->output.right_rumble = right;
  const auto result = ds5_write_current_output(device, ds5_output_update::rumble);
  if (result != DS5_OK) {
    // Failed requests must not restart rumble on the next light or trigger write.
    device->output.left_rumble = device->output.right_rumble = 0;
  }
  return result;
}

ds5_result ds5_set_rumble(ds5_device* device, uint8_t left, uint8_t right) {
  if (!device) return DS5_E_INVALID_ARGUMENT;
  std::lock_guard<std::mutex> lock(device->mutex);
  if (rumble_conflicts(device, left, right)) return DS5_E_AUDIO;
  ds5_cancel_effect_locked(device);
  return ds5_write_rumble_locked(device, left, right);
}

ds5_result ds5_set_haptic_pattern(ds5_device* device, uint8_t left, uint8_t right, uint32_t duration_ms) {
  if (!device) return DS5_E_INVALID_ARGUMENT;
  std::unique_lock<std::mutex> lock(device->mutex);
  if (rumble_conflicts(device, left, right)) return DS5_E_AUDIO;
  const auto generation = ds5_cancel_effect_locked(device);
  const auto result = ds5_write_rumble_locked(device, left, right);
  if (result != DS5_OK || duration_ms == 0u) return result;
  lock.unlock();
  std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
  lock.lock();
  // The output lock stays held through the zero write. A newer request can
  // queue after this check, but its worker cannot write until we release it.
  {
    std::lock_guard<std::mutex> guard(device->effects.mutex);
    if (generation != device->effects.generation) return DS5_OK;
  }
  return ds5_write_rumble_locked(device, 0, 0);
}

static bool valid_trigger(const ds5_trigger_effect& effect) {
  if (effect.mode < DS5_TRIGGER_EFFECT_OFF || effect.mode > DS5_TRIGGER_EFFECT_VIBRATION) {
    ds5_set_last_error_message("Invalid DualSense trigger device or effect");
    return false;
  }
  if (effect.mode >= DS5_TRIGGER_EFFECT_SECTION_RESISTANCE && effect.force &&
      effect.start_position >= effect.end_position) {
    ds5_set_last_error_message("Trigger start position must be less than end position");
    return false;
  }
  return true;
}

ds5_result ds5_set_feedback(ds5_device* device, const ds5_feedback* feedback) {
  if (!device || !feedback || !ds5_validate_struct(feedback->size, feedback->version, sizeof(*feedback))) {
    ds5_set_last_error_message("ds5_set_feedback requires a device and an initialized feedback frame");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (feedback->player_leds > 0x1f || feedback->mic_led < DS5_MIC_LED_OFF || feedback->mic_led > DS5_MIC_LED_PULSE) {
    ds5_set_last_error_message("Invalid player LED mask or microphone LED mode");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (!valid_trigger(feedback->left_trigger) || !valid_trigger(feedback->right_trigger)) {
    return DS5_E_INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> lock(device->mutex);
  if (rumble_conflicts(device, feedback->left_rumble, feedback->right_rumble)) return DS5_E_AUDIO;
  // An asynchronous request can arrive while this synchronous write is pending.
  // Only supersede playback that was already present before the write.
  uint64_t generation;
  {
    std::lock_guard<std::mutex> guard(device->effects.mutex);
    generation = device->effects.generation;
  }
  const auto previous = device->output;
  device->output = *feedback;
  const auto result = ds5_write_current_output(device, ds5_output_update::all);
  if (result != DS5_OK) device->output = previous;
  else ds5_cancel_effect_locked(device, generation);
  return result;
}

ds5_result ds5_set_trigger_effect(ds5_device* device, uint32_t left_trigger, const ds5_trigger_effect* effect) {
  if (!device || !effect) {
    ds5_set_last_error_message("Invalid DualSense trigger device or effect");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (!valid_trigger(*effect)) return DS5_E_INVALID_ARGUMENT;
  std::lock_guard<std::mutex> lock(device->mutex);
  auto& current = left_trigger ? device->output.left_trigger : device->output.right_trigger;
  const auto previous = current;
  current = *effect;
  const auto result = ds5_write_current_output(device, left_trigger ? ds5_output_update::left_trigger
                                                                  : ds5_output_update::right_trigger);
  if (result != DS5_OK) current = previous;
  return result;
}

ds5_result ds5_set_trigger_curve(ds5_device* device, uint32_t left_trigger, const uint8_t* forces, uint32_t count) {
  if (!device || !forces || count != 10u) {
    ds5_set_last_error_message("Trigger curve requires a device and ten force values");
    return DS5_E_INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> lock(device->mutex);
  const auto side = left_trigger ? ds5_output_update::left_trigger : ds5_output_update::right_trigger;
  return ds5_write_current_output(device, side, forces);
}

ds5_result ds5_reset_feedback(ds5_device* device) {
  if (!device) {
    ds5_set_last_error_message("ds5_reset_feedback received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }
  ds5_stop_haptics(device);
  std::lock_guard<std::mutex> lock(device->mutex);
  ds5_cancel_effect_locked(device);
  device->output.left_rumble = 0;
  device->output.right_rumble = 0;
  device->output.mic_led = DS5_MIC_LED_OFF;
  ds5_trigger_effect_off(&device->output.left_trigger);
  ds5_trigger_effect_off(&device->output.right_trigger);
  return ds5_write_current_output(device, ds5_output_update::all);
}

ds5_result ds5_send_raw_output_report(ds5_device* device, const void* bytes, uint32_t size) {
  if (!device || !bytes || size == 0u) {
    ds5_set_last_error_message("ds5_send_raw_output_report received invalid arguments");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Raw output reports are implemented for USB DualSense transport only");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  return write_report(device->handle, static_cast<const uint8_t*>(bytes), size);
}
