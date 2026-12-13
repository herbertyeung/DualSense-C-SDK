#include "core.h"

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
