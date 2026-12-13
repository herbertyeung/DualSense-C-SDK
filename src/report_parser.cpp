#include "report_parser.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {

constexpr uint8_t kStandardInputReportId = 0x01u;
constexpr uint8_t kBluetoothExtendedInputReportId = 0x31u;
constexpr size_t kBluetoothShortReportSize = 10u;
constexpr size_t kBluetoothReportSize = 78u;
static_assert(kUsbReportSize <= DS5_RAW_REPORT_MAX && kBluetoothReportSize <= DS5_RAW_REPORT_MAX);

constexpr size_t kLeftStickXOffset = 0u;
constexpr size_t kLeftStickYOffset = 1u;
constexpr size_t kRightStickXOffset = 2u;
constexpr size_t kRightStickYOffset = 3u;
constexpr size_t kLeftTriggerOffset = 4u;
constexpr size_t kRightTriggerOffset = 5u;
constexpr size_t kButton0Offset = 7u;
constexpr size_t kButton1Offset = 8u;
constexpr size_t kButton2Offset = 9u;
constexpr size_t kImuOffset = 15u;
constexpr size_t kFirstTouchOffset = 32u;
constexpr size_t kSecondTouchOffset = 36u;
constexpr size_t kBatteryOffset = 52u;

constexpr size_t kBluetoothShortLeftStickXOffset = 1u;
constexpr size_t kBluetoothShortLeftStickYOffset = 2u;
constexpr size_t kBluetoothShortRightStickXOffset = 3u;
constexpr size_t kBluetoothShortRightStickYOffset = 4u;
constexpr size_t kBluetoothShortButton0Offset = 5u;
constexpr size_t kBluetoothShortButton1Offset = 6u;
constexpr size_t kBluetoothShortButton2Offset = 7u;
constexpr size_t kBluetoothShortLeftTriggerOffset = 8u;
constexpr size_t kBluetoothShortRightTriggerOffset = 9u;

constexpr size_t kTouchStatusAndIdOffset = 0u;
constexpr size_t kTouchXLowOffset = 1u;
constexpr size_t kTouchXYHighOffset = 2u;
constexpr size_t kTouchYHighOffset = 3u;

int16_t read_i16_le(const uint8_t* bytes) {
  return static_cast<int16_t>(static_cast<uint16_t>(bytes[0]) | (static_cast<uint16_t>(bytes[1]) << 8));
}

uint8_t battery_percent(uint8_t status) {
  const unsigned charging = status >> 4;
  const unsigned band = status & 0x0fu;
  if (band > 10u) return 0u;
  if (charging == 2u) return 100u;
  if (charging > 2u) return 0u;
  // Charging and discharging report 10% bands. Use the midpoint as in hid-playstation.
  return static_cast<uint8_t>(std::min(100u, band * 10u + 5u));
}

void parse_touch_point(const uint8_t* bytes, ds5_touch_point* point) {
  point->active = (bytes[kTouchStatusAndIdOffset] & 0x80u) == 0u ? 1u : 0u;
  point->id = bytes[kTouchStatusAndIdOffset] & 0x7fu;
  point->x = static_cast<uint16_t>(bytes[kTouchXLowOffset] | ((bytes[kTouchXYHighOffset] & 0x0fu) << 8));
  point->y = static_cast<uint16_t>(((bytes[kTouchXYHighOffset] >> 4) & 0x0fu) | (bytes[kTouchYHighOffset] << 4));
}

void parse_standard_buttons(uint8_t b0, uint8_t b1, uint8_t b2, ds5_state* state, bool has_mute) {
  const uint8_t dpad = b0 & 0x0fu;
  state->dpad = dpad <= DS5_DPAD_NONE ? static_cast<ds5_dpad>(dpad) : DS5_DPAD_NONE;

  if (b0 & 0x10u) state->buttons |= DS5_BUTTON_SQUARE;
  if (b0 & 0x20u) state->buttons |= DS5_BUTTON_CROSS;
  if (b0 & 0x40u) state->buttons |= DS5_BUTTON_CIRCLE;
  if (b0 & 0x80u) state->buttons |= DS5_BUTTON_TRIANGLE;
  if (b1 & 0x01u) state->buttons |= DS5_BUTTON_L1;
  if (b1 & 0x02u) state->buttons |= DS5_BUTTON_R1;
  if (b1 & 0x04u) state->buttons |= DS5_BUTTON_L2;
  if (b1 & 0x08u) state->buttons |= DS5_BUTTON_R2;
  if (b1 & 0x10u) state->buttons |= DS5_BUTTON_CREATE;
  if (b1 & 0x20u) state->buttons |= DS5_BUTTON_OPTIONS;
  if (b1 & 0x40u) state->buttons |= DS5_BUTTON_L3;
  if (b1 & 0x80u) state->buttons |= DS5_BUTTON_R3;
  if (b2 & 0x01u) state->buttons |= DS5_BUTTON_PS;
  if (b2 & 0x02u) state->buttons |= DS5_BUTTON_TOUCHPAD;
  if (has_mute && (b2 & 0x04u)) state->buttons |= DS5_BUTTON_MUTE;
}

uint32_t crc32_byte(uint32_t crc, uint8_t byte) {
  crc ^= byte;
  for (unsigned bit = 0; bit < 8; ++bit) {
    crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
  }
  return crc;
}

bool valid_bluetooth_crc(const uint8_t* report) {
  // The HID input transaction prefix participates in the CRC but Windows omits it.
  constexpr size_t checksum_offset = kBluetoothReportSize - 4u;
  uint32_t crc = crc32_byte(0xffffffffu, 0xa1u);
  for (size_t index = 0; index < checksum_offset; ++index) {
    crc = crc32_byte(crc, report[index]);
  }
  const uint8_t* checksum = report + checksum_offset;
  const uint32_t expected = checksum[0] | (uint32_t{checksum[1]} << 8) |
                            (uint32_t{checksum[2]} << 16) | (uint32_t{checksum[3]} << 24);
  return ~crc == expected;
}

void parse_bluetooth_short(const uint8_t* bytes, ds5_state* state) {
  state->left_stick_x = bytes[kBluetoothShortLeftStickXOffset];
  state->left_stick_y = bytes[kBluetoothShortLeftStickYOffset];
  state->right_stick_x = bytes[kBluetoothShortRightStickXOffset];
  state->right_stick_y = bytes[kBluetoothShortRightStickYOffset];
  parse_standard_buttons(bytes[kBluetoothShortButton0Offset], bytes[kBluetoothShortButton1Offset],
                         bytes[kBluetoothShortButton2Offset], state, false);
  state->left_trigger = bytes[kBluetoothShortLeftTriggerOffset];
  state->right_trigger = bytes[kBluetoothShortRightTriggerOffset];
}

void parse_extended(const uint8_t* payload, ds5_state* state) {
  state->left_stick_x = payload[kLeftStickXOffset];
  state->left_stick_y = payload[kLeftStickYOffset];
  state->right_stick_x = payload[kRightStickXOffset];
  state->right_stick_y = payload[kRightStickYOffset];
  state->left_trigger = payload[kLeftTriggerOffset];
  state->right_trigger = payload[kRightTriggerOffset];
  parse_standard_buttons(payload[kButton0Offset], payload[kButton1Offset], payload[kButton2Offset], state, true);
  state->battery_percent = battery_percent(payload[kBatteryOffset]);
  const uint8_t* imu = payload + kImuOffset;
  state->gyro_x = read_i16_le(imu);
  state->gyro_y = read_i16_le(imu + 2u);
  state->gyro_z = read_i16_le(imu + 4u);
  state->accel_x = read_i16_le(imu + 6u);
  state->accel_y = read_i16_le(imu + 8u);
  state->accel_z = read_i16_le(imu + 10u);
  parse_touch_point(payload + kFirstTouchOffset, &state->touch[0]);
  parse_touch_point(payload + kSecondTouchOffset, &state->touch[1]);
}

}  // namespace

bool ds5_internal_gyro_scale(const uint8_t* report, size_t size, std::array<float, 3>& scale) {
  if (!report || size < kCalibrationReportSize || report[0] != 0x05) return false;
  const int speed = read_i16_le(report + 19) + read_i16_le(report + 21);
  if (speed <= 0) return false;
  std::array<float, 3> computed{};
  for (size_t axis = 0; axis < computed.size(); ++axis) {
    const int bias = read_i16_le(report + 1 + axis * 2);
    const int positive = read_i16_le(report + 7 + axis * 4);
    const int negative = read_i16_le(report + 9 + axis * 4);
    // As in hid-playstation, the factory bias belongs to the calibration span.
    const int span = std::abs(positive - bias) + std::abs(negative - bias);
    if (span == 0) return false;
    computed[axis] = static_cast<float>(speed) / static_cast<float>(span);
  }
  scale = computed;
  return true;
}

ds5_capabilities ds5_internal_capabilities_for_transport(ds5_transport transport, uint8_t input_report_id) {
  ds5_capabilities caps{};
  ds5_capabilities_init(&caps);
  caps.transport = transport;
  if (transport != DS5_TRANSPORT_USB && transport != DS5_TRANSPORT_BLUETOOTH) return caps;

  caps.flags = DS5_CAP_INPUT | DS5_CAP_RAW_REPORTS;
  if (transport == DS5_TRANSPORT_USB || input_report_id == kBluetoothExtendedInputReportId) {
    caps.flags |= DS5_CAP_TOUCHPAD | DS5_CAP_IMU;
  }
  if (transport == DS5_TRANSPORT_USB) {
    caps.flags |= DS5_CAP_LIGHTBAR | DS5_CAP_PLAYER_LEDS | DS5_CAP_MIC_LED | DS5_CAP_CLASSIC_RUMBLE |
                  DS5_CAP_HAPTICS | DS5_CAP_ADAPTIVE_TRIGGERS | DS5_CAP_AUDIO_SPEAKER |
                  DS5_CAP_AUDIO_MICROPHONE | DS5_CAP_HEADSET_JACK;
  }

  return caps;
}

ds5_result ds5_internal_parse_input_report(const uint8_t* bytes, size_t size, ds5_transport transport, ds5_state* state) {
  if (!bytes || !state || size == 0u) {
    return DS5_E_INVALID_ARGUMENT;
  }

  const bool usb = transport == DS5_TRANSPORT_USB && bytes[0] == kStandardInputReportId && size == kUsbReportSize;
  const bool bluetooth = transport == DS5_TRANSPORT_BLUETOOTH;
  // Windows may pad a simple Bluetooth report to the maximum length. Its ID still selects the layout.
  const bool simple = bluetooth && bytes[0] == kStandardInputReportId &&
                      (size == kBluetoothShortReportSize || size == kBluetoothReportSize);
  const bool extended = bluetooth && bytes[0] == kBluetoothExtendedInputReportId && size == kBluetoothReportSize;
  if (!usb && !simple && !extended) return DS5_E_INVALID_ARGUMENT;
  if (extended && !valid_bluetooth_crc(bytes)) return DS5_E_IO;

  ds5_state_init(state);
  state->transport = transport;
  if (simple) {
    parse_bluetooth_short(bytes, state);
  } else {
    parse_extended(bytes + (usb ? 1u : 2u), state);
  }
  state->raw_report_size = static_cast<uint32_t>(size);
  std::memcpy(state->raw_report, bytes, size);
  return DS5_OK;
}
