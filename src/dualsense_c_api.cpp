#include "core.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

namespace {
struct DispatchGuard {
  std::atomic_flag& active;
  ~DispatchGuard() { active.clear(); }
};

ds5_event make_event(ds5_event_type type) {
  ds5_event event{};
  event.size = sizeof(event);
  event.version = DS5_STRUCT_VERSION;
  event.type = type;
  ds5_state_init(&event.state);
  return event;
}
}  // namespace

ds5_result ds5_poll_event(ds5_device* device, uint32_t timeout_ms, ds5_event_callback callback, void* user_data) {
  if (!device || !callback) {
    ds5_set_last_error_message("Event polling requires a device and callback");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Event polling requires USB");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  if (device->dispatching.test_and_set()) {
    ds5_set_last_error_message("Event polling is already active on this device");
    return DS5_E_INVALID_ARGUMENT;
  }
  DispatchGuard guard{device->dispatching};
  auto event = make_event(DS5_EVENT_INPUT);
  const auto read = ds5_poll_state_timeout(device, timeout_ms, &event.state);
  if (read != DS5_OK) return read;
  const auto gesture = ds5_get_gesture(device, &event.state, &event.gesture);
  if (gesture != DS5_OK) return gesture;
  event.pressed = event.state.buttons & ~device->previous_buttons;
  event.released = device->previous_buttons & ~event.state.buttons;
  device->previous_buttons = event.state.buttons;
  event.jack_flags = static_cast<uint32_t>(device->jack_flags.load());
  callback(device, &event, user_data);
  return DS5_OK;
}

bool ds5_matches_usb(const ds5_device_info& selected, const ds5_device_info& candidate) {
  if (candidate.transport != DS5_TRANSPORT_USB) return false;
  if (!selected.path[0]) return true;
  if (selected.vendor_id != candidate.vendor_id || selected.product_id != candidate.product_id) return false;
  if (selected.serial[0]) return std::strncmp(selected.serial, candidate.serial, DS5_MAX_NAME) == 0;
  return std::strncmp(selected.path, candidate.path, DS5_MAX_PATH) == 0;
}

ds5_result ds5_usb_session_create(ds5_context* context, const ds5_device_info* selected, ds5_usb_session** session) {
  if (session) *session = nullptr;
  if (!context || !session || (selected && (!ds5_validate_struct(selected->size, selected->version, sizeof(*selected))
                                           || !selected->path[0]))) {
    ds5_set_last_error_message("USB session requires a context, output and valid optional USB selection");
    return DS5_E_INVALID_ARGUMENT;
  }
  if (selected && selected->transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Only USB controllers can be selected for reconnect");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  auto* opened = new (std::nothrow) ds5_usb_session();
  if (!opened) {
    ds5_set_last_error_message("Cannot allocate USB session");
    return DS5_E_OPEN_FAILED;
  }
  opened->context = context;
  if (selected) opened->selected = *selected;
  *session = opened;
  return DS5_OK;
}

ds5_result ds5_open_usb_candidates(ds5_usb_session& session, const ds5_device_info* devices,
                                    uint32_t count, decltype(&ds5_open) open_device) {
  const bool selected = session.selected.path[0] != 0;
  for (uint32_t index = 0; index < count; ++index) {
    const auto& candidate = devices[index];
    if (!ds5_matches_usb(session.selected, candidate)) continue;
    const auto result = open_device(session.context, &candidate, &session.device);
    // An unbound candidate may have disappeared between enumeration and open.
    if (selected) return result;
    if (result != DS5_OK) continue;
    session.selected = candidate;
    return DS5_OK;
  }
  return DS5_E_TIMEOUT;
}

namespace {
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;
constexpr Milliseconds scan_interval{250};

ds5_result connect_usb(ds5_usb_session& session, uint32_t timeout_ms) {
  const auto now = Clock::now();
  if (now < session.next_scan) {
    if (timeout_ms) std::this_thread::sleep_until(std::min(session.next_scan, now + Milliseconds(timeout_ms)));
    if (Clock::now() < session.next_scan) return DS5_E_TIMEOUT;
  }
  session.next_scan = Clock::now() + scan_interval;
  std::vector<ds5_device_info> devices(4);
  uint32_t count = 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    for (auto& info : devices) ds5_device_info_init(&info);
    const auto result = ds5_enumerate(session.context, devices.data(), static_cast<uint32_t>(devices.size()), &count);
    if (result == DS5_E_INSUFFICIENT_BUFFER) {
      if (attempt == 1) return DS5_E_TIMEOUT;
      devices.resize(count);
      continue;
    }
    if (result != DS5_OK) return result;
    break;
  }
  return ds5_open_usb_candidates(session, devices.data(), count, ds5_open);
}
}  // namespace

ds5_result ds5_usb_session_poll(ds5_usb_session* session, uint32_t timeout_ms,
                                ds5_event_callback callback, void* user_data) {
  if (!session || !callback || session->dispatching.test_and_set()) {
    ds5_set_last_error_message("Session polling requires an idle USB session and a callback");
    return DS5_E_INVALID_ARGUMENT;
  }
  DispatchGuard guard{session->dispatching};
  if (!session->device) {
    const auto result = connect_usb(*session, timeout_ms);
    if (result != DS5_OK) return result;
    const auto event = make_event(DS5_EVENT_CONNECTED);
    callback(session->device, &event, user_data);
    return DS5_OK;
  }
  const auto result = ds5_poll_event(session->device, timeout_ms, callback, user_data);
  // Malformed reports are input errors, not a reason to tear down a working controller.
  if (result != DS5_E_IO || !session->device->input_failed) return result;
  ds5_close(session->device);
  session->device = nullptr;
  session->next_scan = Clock::now() + scan_interval;
  const auto event = make_event(DS5_EVENT_DISCONNECTED);
  callback(nullptr, &event, user_data);
  return DS5_OK;
}

void ds5_usb_session_destroy(ds5_usb_session* session) {
  if (!session) return;
  ds5_close(session->device);
  delete session;
}
