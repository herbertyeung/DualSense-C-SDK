#include <dualsense/dualsense.h>

#include <algorithm>

void ds5_capabilities_init(ds5_capabilities* capabilities) {
  if (!capabilities) return;
  *capabilities = {};
  capabilities->size = sizeof(*capabilities);
  capabilities->version = DS5_STRUCT_VERSION;
}

void ds5_state_init(ds5_state* state) {
  if (!state) return;
  *state = {};
  state->size = sizeof(*state);
  state->version = DS5_STRUCT_VERSION;
  state->dpad = DS5_DPAD_NONE;
}

void ds5_feedback_init(ds5_feedback* feedback) {
  if (!feedback) return;
  *feedback = {};
  feedback->size = sizeof(*feedback);
  feedback->version = DS5_STRUCT_VERSION;
}

int ds5_touch_coordinates(const ds5_touch_point* point, float* x, float* y) {
  if (!point || !x || !y || !point->active) return 0;
  *x = std::min(point->x / 1919.0f, 1.0f);
  *y = std::min(point->y / 1079.0f, 1.0f);
  return 1;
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
