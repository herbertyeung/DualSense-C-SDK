#include "output_report.h"

#include <algorithm>

namespace {

constexpr uint8_t kValidFlag0CompatibleVibration = 1u << 0u;
constexpr uint8_t kValidFlag0HapticsSelect = 1u << 1u;
constexpr uint8_t kValidFlag0RightTriggerMotor = 1u << 2u;
constexpr uint8_t kValidFlag0LeftTriggerMotor = 1u << 3u;
constexpr uint8_t kValidFlag1MicLed = 1u << 0u;
constexpr uint8_t kValidFlag1Lightbar = 1u << 2u;
constexpr uint8_t kValidFlag1PlayerLeds = 1u << 4u;
constexpr uint8_t kValidFlag1AudioControl2 = 1u << 7u;
constexpr uint8_t kSpeakerPreampPlus6Db = 0x02;

constexpr uint32_t kUsbOutputReportSize = 48u;
constexpr uint8_t kUsbOutputReportId = 0x02u;
constexpr size_t kReportIdOffset = 0u;
constexpr size_t kValidFlag0Offset = 1u;
constexpr size_t kValidFlag1Offset = 2u;
constexpr size_t kRightRumbleOffset = 3u;
constexpr size_t kLeftRumbleOffset = 4u;
constexpr size_t kMicLedOffset = 9u;
constexpr size_t kRightTriggerOffset = 11u;
constexpr size_t kLeftTriggerOffset = 22u;
constexpr size_t kAudioControl2Offset = 38u;
constexpr size_t kPlayerLedsOffset = 44u;
constexpr size_t kLightbarRedOffset = 45u;
constexpr size_t kLightbarGreenOffset = 46u;
constexpr size_t kLightbarBlueOffset = 47u;

constexpr uint8_t kTriggerOff = 0x05;
constexpr uint8_t kTriggerCurve = 0x21;
constexpr uint8_t kTriggerBreak = 0x25;
constexpr uint8_t kTriggerVibration = 0x26;

unsigned trigger_zone(uint8_t position) {
  return position * 10u / 256u;
}

void write_zones(uint8_t* target, const uint8_t* forces, uint8_t frequency) {
  unsigned active = 0;
  uint32_t levels = 0;
  for (unsigned zone = 0; zone < 10; ++zone) {
    if (!forces[zone]) continue;
    active |= 1u << zone;
    // A set bit selects a zone. Its three-bit level then encodes strengths 1..8.
    levels |= ((forces[zone] - 1u) / 32u) << (3u * zone);
  }
  if (!active) {
    target[0] = kTriggerOff;
    return;
  }
  target[0] = frequency ? kTriggerVibration : kTriggerCurve;
  target[1] = static_cast<uint8_t>(active);
  target[2] = static_cast<uint8_t>(active >> 8);
  for (unsigned index = 0; index < 4; ++index) {
    target[3 + index] = static_cast<uint8_t>(levels >> (8u * index));
  }
  target[9] = frequency;
}

void write_trigger(uint8_t* target, const ds5_trigger_effect& effect) {
  target[0] = kTriggerOff;
  if (!effect.force) return;
  switch (effect.mode) {
    case DS5_TRIGGER_EFFECT_CONSTANT_RESISTANCE:
      target[0] = 0x01;
      target[1] = effect.start_position;
      target[2] = effect.force;
      break;
    case DS5_TRIGGER_EFFECT_SECTION_RESISTANCE:
      target[0] = 0x02;
      target[1] = effect.start_position;
      target[2] = effect.end_position;
      target[3] = effect.force;
      break;
    case DS5_TRIGGER_EFFECT_WEAPON: {
      // The break effect only supports start zones 2..7 and end zones up to 8.
      const unsigned start = std::clamp(trigger_zone(effect.start_position), 2u, 7u);
      const unsigned end = std::clamp(trigger_zone(effect.end_position), start + 1u, 8u);
      const unsigned mask = (1u << start) | (1u << end);
      target[0] = kTriggerBreak;
      target[1] = static_cast<uint8_t>(mask);
      target[2] = static_cast<uint8_t>(mask >> 8);
      target[3] = static_cast<uint8_t>((effect.force - 1u) / 32u);
      break;
    }
    case DS5_TRIGGER_EFFECT_VIBRATION: {
      if (!effect.frequency) return;
      uint8_t forces[10]{};
      for (unsigned zone = trigger_zone(effect.start_position); zone <= trigger_zone(effect.end_position); ++zone) {
        forces[zone] = effect.force;
      }
      write_zones(target, forces, effect.frequency);
      break;
    }
    default: break;
  }
}

}  // namespace

ds5_internal_output_report ds5_internal_build_headphones_report() {
  auto report = ds5_internal_build_usb_output_report(nullptr);
  // Output path zero routes independent L/R channels to the jack and mutes the speaker.
  report.bytes[kValidFlag0Offset] = 1u << 7u;
  return report;
}

ds5_internal_output_report ds5_internal_build_speaker_report() {
  ds5_internal_output_report report{};
  report.size = kUsbOutputReportSize;
  report.bytes[kReportIdOffset] = kUsbOutputReportId;
  report.bytes[kValidFlag0Offset] = (1u << 5u) | (1u << 7u);
  report.bytes[kValidFlag1Offset] = kValidFlag1AudioControl2;
  report.bytes[6] = 0x54;
  report.bytes[8] = 3u << 4u;
  report.bytes[kAudioControl2Offset] = kSpeakerPreampPlus6Db;
  return report;
}

ds5_internal_output_report ds5_internal_build_usb_output_report(
    const ds5_output_state* state, ds5_output_update update, const uint8_t* curve) {
  ds5_internal_output_report report{};
  report.size = kUsbOutputReportSize;

  report.bytes[kReportIdOffset] = kUsbOutputReportId;
  if (!state) return report;
  // A stop is a motor update even when both amplitudes are zero. Unrelated
  // light/trigger updates must not switch an idle device out of audio mode.
  if (update == ds5_output_update::all || update == ds5_output_update::rumble ||
      (update != ds5_output_update::all_except_rumble && (state->left_rumble || state->right_rumble))) {
    report.bytes[kValidFlag0Offset] = kValidFlag0CompatibleVibration | kValidFlag0HapticsSelect;
    report.bytes[kRightRumbleOffset] = state->right_rumble;
    report.bytes[kLeftRumbleOffset] = state->left_rumble;
  }
  if (update == ds5_output_update::left_trigger || update == ds5_output_update::right_trigger) {
    const bool left = update == ds5_output_update::left_trigger;
    report.bytes[kValidFlag0Offset] |= left ? kValidFlag0LeftTriggerMotor : kValidFlag0RightTriggerMotor;
    uint8_t* block = report.bytes + (left ? kLeftTriggerOffset : kRightTriggerOffset);
    if (curve) write_zones(block, curve, 0);
    else write_trigger(block, left ? state->left_trigger : state->right_trigger);
    return report;
  }

  report.bytes[kValidFlag1Offset] = kValidFlag1MicLed | kValidFlag1Lightbar | kValidFlag1PlayerLeds;
  report.bytes[kMicLedOffset] = static_cast<uint8_t>(state->mic_led);
  if (update == ds5_output_update::all || update == ds5_output_update::all_except_rumble) {
    report.bytes[kValidFlag0Offset] |= kValidFlag0RightTriggerMotor | kValidFlag0LeftTriggerMotor;
    write_trigger(&report.bytes[kRightTriggerOffset], state->right_trigger);
    write_trigger(&report.bytes[kLeftTriggerOffset], state->left_trigger);
  }
  report.bytes[kPlayerLedsOffset] = state->player_leds & 0x1fu;
  report.bytes[kLightbarRedOffset] = state->lightbar_r;
  report.bytes[kLightbarGreenOffset] = state->lightbar_g;
  report.bytes[kLightbarBlueOffset] = state->lightbar_b;
  return report;
}
