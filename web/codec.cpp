#include "output_report.h"
#include "report_parser.h"

#include <array>
#include <cstdint>

namespace {
// A module instance belongs to one controller. Do not expose compiler-specific
// ds5_state padding or Windows handle sizes to JavaScript.
std::array<uint8_t, kUsbReportSize> input{};
std::array<float, 21> values{};
std::array<uint8_t, 16> output{};
ds5_internal_output_report report{};

void trigger(ds5_trigger_effect& effect, const uint8_t* params) {
  const auto start = params[1], end = params[2], force = params[3];
  switch (params[0]) {
    case 1: ds5_trigger_effect_constant_resistance(&effect, start, force); break;
    case 2: ds5_trigger_effect_section_resistance(&effect, start, end, force); break;
    case 3: ds5_trigger_effect_weapon(&effect, start, end, force); break;
    case 4: ds5_trigger_effect_vibration(&effect, start, end, force, params[4]); break;
    default: ds5_trigger_effect_off(&effect);
  }
}
}  // namespace

extern "C" {
uint8_t* ds5_input() { return input.data(); }
uint8_t* ds5_output() { return output.data(); }
uint8_t* ds5_report() { return report.bytes; }

float* ds5_decode(unsigned length) {
  ds5_state state{};
  if (ds5_internal_parse_input_report(input.data(), length, DS5_TRANSPORT_USB, &state) != DS5_OK)
    return nullptr;
  values = {float(state.buttons), float(state.dpad), float(state.battery_percent),
            state.left_stick_x / 127.5f - 1, state.left_stick_y / 127.5f - 1,
            state.right_stick_x / 127.5f - 1, state.right_stick_y / 127.5f - 1,
            state.left_trigger / 255.f, state.right_trigger / 255.f,
            float(state.gyro_x), float(state.gyro_y), float(state.gyro_z),
            float(state.accel_x), float(state.accel_y), float(state.accel_z)};
  for (unsigned i = 0; i < 2; ++i) {
    float* contact = values.data() + 15 + i * 3;
    contact[0] = ds5_touch_coordinates(&state.touch[i], contact + 1, contact + 2);
  }
  return values.data();
}

unsigned ds5_encode() {
  ds5_output_state state{};
  state.lightbar_r = output[0];
  state.lightbar_g = output[1];
  state.lightbar_b = output[2];
  state.player_leds = output[3];
  state.left_rumble = output[4];
  state.right_rumble = output[5];
  trigger(state.left_trigger, output.data() + 6);
  trigger(state.right_trigger, output.data() + 11);
  report = ds5_internal_build_usb_output_report(&state);
  return report.size;
}
}
