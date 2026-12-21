#include "core.h"

#include <algorithm>
#include <iterator>

namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;
using Key = ds5_rumble_keyframe;

// The worker sleeps on absolute deadlines. If HID is slow, sample the current
// position after acquiring the output lock instead of replaying a backlog.
void run(ds5_device* device) {
  auto& player = device->effects;
  std::unique_lock<std::mutex> lock(player.mutex);
  for (;;) {
    player.changed.wait(lock, [&] { return player.shutdown || player.count; });
    if (player.shutdown) return;
    lock.unlock();
    std::unique_lock<std::mutex> output(device->mutex);
    lock.lock();
    if (player.shutdown || !player.count) continue;
    const auto generation = player.generation;
    const auto now = Clock::now();
    // A duration-only pulse starts at dispatch, even if bringing up the
    // worker took longer than the pulse. Timelines stay on the event clock.
    if (player.pulse_pending) {
      player.start = now;
      player.pulse_pending = false;
    }
    const auto elapsed = std::chrono::duration_cast<Ms>(now - player.start).count();
    const bool done = elapsed >= player.frames[player.count - 1].time_ms;
    const auto sample = done ? Key{} : ds5_sample_rumble(player.frames.data(), player.count,
                                                         static_cast<uint32_t>(elapsed));
    const auto deadline = player.start + Ms(sample.time_ms);
    lock.unlock();
    auto result = DS5_OK;
    if (sample.left != device->output.left_rumble || sample.right != device->output.right_rumble) {
      result = ds5_write_rumble_locked(device, sample.left, sample.right);
      if (result != DS5_OK && (sample.left || sample.right)) {
        // Best effort on a failed link. Never let the cached pulse reappear on a later LED write.
        ds5_write_rumble_locked(device, 0, 0);
      }
    }
    output.unlock();
    lock.lock();
    if (generation != player.generation) continue;
    if (done || result != DS5_OK) {
      player.count = 0;
      player.result = result;
      continue;
    }
    player.changed.wait_until(lock, deadline, [&] {
      return player.shutdown || player.generation != generation;
    });
  }
}

ds5_result start(ds5_device* device, const Key* keys, uint32_t count, uint8_t strength, bool pulse = false) {
  if (!device || !keys || count < 2 || count > DS5_MAX_RUMBLE_KEYFRAMES || keys[0].time_ms ||
      keys[count - 1].left || keys[count - 1].right) {
    ds5_set_last_error_message("Rumble requires a device and 2..64 keys starting at 0 ms and ending at zero power");
    return DS5_E_INVALID_ARGUMENT;
  }
  for (uint32_t i = 1; i < count; ++i) {
    if (keys[i].time_ms <= keys[i - 1].time_ms) {
      ds5_set_last_error_message("Rumble key times must strictly increase");
      return DS5_E_INVALID_ARGUMENT;
    }
  }
  if (device->info.transport != DS5_TRANSPORT_USB) {
    ds5_set_last_error_message("Rumble effects require USB");
    return DS5_E_UNSUPPORTED_TRANSPORT;
  }
  auto& player = device->effects;
  std::lock_guard<std::mutex> lock(player.mutex);
  if (device->haptics.running) {
    ds5_set_last_error_message("Stop waveform haptics before starting a rumble effect");
    return DS5_E_AUDIO;
  }
  if (!player.worker.joinable()) {
    try {
      player.worker = std::thread(run, device);
    } catch (...) {
      ds5_set_last_error_message("Cannot start the rumble worker");
      return DS5_E_IO;
    }
  }
  const auto scale = [strength](uint8_t v) { return static_cast<uint8_t>((v * strength + 127) / 255); };
  for (uint32_t i = 0; i < count; ++i) {
    player.frames[i] = {keys[i].time_ms, scale(keys[i].left), scale(keys[i].right)};
  }
  player.count = count;
  player.pulse_pending = pulse;
  player.start = Clock::now();
  player.result = DS5_OK;
  ++player.generation;
  player.changed.notify_one();
  return DS5_OK;
}
}  // namespace

// Returns both motor levels and the next sample time. Flat segments need no periodic wakeups.
ds5_rumble_keyframe ds5_sample_rumble(const Key* frames, uint32_t count, uint32_t elapsed) {
  for (uint32_t i = 1; i < count; ++i) {
    const auto& b = frames[i];
    if (elapsed >= b.time_ms) continue;
    const auto& a = frames[i - 1];
    if (a.left == b.left && a.right == b.right) return b;
    const auto fraction = double(elapsed - a.time_ms) / (b.time_ms - a.time_ms);
    const auto mix = [fraction](int from, int to) {
      return static_cast<uint8_t>(from + (to - from) * fraction + 0.5);
    };
    return {elapsed + std::min(8u, b.time_ms - elapsed), mix(a.left, b.left), mix(a.right, b.right)};
  }
  return {};
}

ds5_result ds5_rumble_async(ds5_device* device, uint8_t left, uint8_t right, uint32_t duration_ms) {
  if (!duration_ms) {
    ds5_set_last_error_message("An asynchronous rumble pulse requires a positive duration");
    return DS5_E_INVALID_ARGUMENT;
  }
  const Key keys[] = {{0,left,right},{duration_ms - 1,left,right},{duration_ms,0,0}};
  return duration_ms == 1 ? start(device, keys + 1, 2, 255, true) : start(device, keys, 3, 255, true);
}

ds5_result ds5_play_effect(ds5_device* device, ds5_effect effect, uint8_t strength) {
  const auto play = [&](const auto& keys) {
    return start(device, keys, static_cast<uint32_t>(std::size(keys)), strength);
  };
  switch (effect) {
    // Generated from config/rumble-presets.json
    case DS5_EFFECT_PISTOL: {
      static constexpr Key keys[] = {{0,145,220},{25,100,150},{55,60,70},{100,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_RIFLE: {
      static constexpr Key keys[] = {{0,120,185},{20,80,110},{45,30,45},{70,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_CORE: {
      static constexpr Key keys[] = {{0,220,240},{45,190,120},{90,120,75},{190,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_SWITCH: {
      static constexpr Key keys[] = {{0,30,48},{38,0,0},{229,0,0},{230,55,80},{285,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_RELOAD: {
      static constexpr Key keys[] = {{0,35,60},{50,0,0},{299,0,0},{300,65,90},{350,0,0},{599,0,0},{600,95,110},{660,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_EMPTY: {
      static constexpr Key keys[] = {{0,15,75},{35,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_EXPLOSION: {
      static constexpr Key keys[] = {{0,230,190},{60,255,110},{160,145,50},{360,80,20},{600,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_HEARTBEAT: {
      static constexpr Key keys[] = {{0,120,50},{85,0,0},{145,0,0},{165,85,30},{245,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_ENGINE: {
      static constexpr Key keys[] = {{0,35,12},{100,68,25},{190,42,20},{280,92,38},{420,68,28},{550,0,0}};
      return play(keys);
    }
    case DS5_EFFECT_RAIN: {
      static constexpr Key keys[] = {{0,8,42},{30,0,0},{95,0,0},{100,26,8},{128,0,0},{210,0,0},{220,12,54},{255,0,0}};
      return play(keys);
    }
    // End generated presets
    default:
      ds5_set_last_error_message("Unknown rumble preset");
      return DS5_E_INVALID_ARGUMENT;
  }
}

ds5_result ds5_play_rumble_sequence(ds5_device* device, const Key* frames, uint32_t count) {
  return start(device, frames, count, 255);
}

ds5_result ds5_effect_status(ds5_device* device, uint32_t* playing) {
  if (!device || !playing) {
    ds5_set_last_error_message("Effect status requires a device and playing output");
    return DS5_E_INVALID_ARGUMENT;
  }
  auto& player = device->effects;
  std::lock_guard<std::mutex> lock(player.mutex);
  *playing = player.count ? 1u : 0u;
  if (player.result != DS5_OK) ds5_set_last_error_message("USB rumble effect write failed");
  return player.result;
}

uint64_t ds5_cancel_effect_locked(ds5_device* device, std::optional<uint64_t> expected) {
  auto& player = device->effects;
  std::lock_guard<std::mutex> lock(player.mutex);
  if (expected && *expected != player.generation) return player.generation;
  player.count = 0;
  player.result = DS5_OK;
  player.changed.notify_one();
  return ++player.generation;
}

ds5_result ds5_stop_effect(ds5_device* device) {
  return ds5_set_rumble(device, 0, 0);
}

void ds5_shutdown_effects(ds5_device* device) {
  auto& player = device->effects;
  bool active;
  {
    std::lock_guard<std::mutex> lock(player.mutex);
    active = player.count != 0;
    player.shutdown = true;
    player.changed.notify_one();
  }
  if (player.worker.joinable()) player.worker.join();
  if (active) ds5_stop_effect(device);
}
