# DualSense Component Library User Guide

## English

This component library provides a Windows C API and a small C++ RAII wrapper for finding, opening, reading, and driving a Sony PlayStation 5 DualSense controller. The v1 target is Windows 10/11 with the controller connected by USB for full output support.

### Supported Environment

- Platform: Windows 10/11.
- Build system: CMake 3.24 or newer.
- Compiler: MSVC or another Windows C/C++ toolchain supported by CMake.
- Controller: Sony PS5 DualSense.
- Best transport: USB. Bluetooth may enumerate and can be opened for input polling when Windows exposes a readable HID path, but v1 does not implement Bluetooth output control.

### Build

Configure and build with Visual Studio:

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 17 2022" -A x64
cmake --build build-vs2026 --config Debug
ctest --test-dir build-vs2026 -C Debug --output-on-failure
```

Configure and build with NMake:

```powershell
cmake -S . -B build-nmake -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-nmake
ctest --test-dir build-nmake --output-on-failure
```

Useful build options:

| Option | Default | Meaning |
| --- | --- | --- |
| `DS5_BUILD_SHARED` | `ON` | Builds `dualsense.dll` in addition to the static library. |
| `DS5_BUILD_TESTS` | `ON` | Builds `dualsense_tests`. |
| `DS5_BUILD_SAMPLES` | `ON` | Builds `c_api_sample`, `cpp_sample` and `usb_events`. |
| `DS5_BUILD_TOOLS` | `ON` | Builds `dualsense_diag` and `dualsense_ship_demo`. |

### Install And Consume

Install the SDK to a prefix:

```powershell
cmake --install build-vs2026 --config Debug --prefix C:\SDKs\DualSense
```

Use it from another CMake project:

```cmake
find_package(DualSense CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE DualSense::dualsense_static)
```

See `docs/packaging.md` and `examples/cmake-consumer` for a complete installed-consumer example.

### API Overview

The C API is declared in `include/dualsense/dualsense.h`.

| Area | Main API | Notes |
| --- | --- | --- |
| Lifetime | `ds5_init`, `ds5_shutdown` | Create one context, then shut it down when all devices and audio captures are finished. |
| Version/errors | `ds5_get_version`, `ds5_get_version_string`, `ds5_result_to_string`, `ds5_get_last_error` | Query runtime version, map result codes, and read thread-local failure details. |
| Struct helpers | `ds5_*_init` helpers | Initialize public structs with the correct `size` and `version` before passing them to the SDK. |
| Discovery | `ds5_enumerate` | First call with `devices = NULL` and `capacity = 0` to obtain the count. |
| Open/close | `ds5_open`, `ds5_close` | Open a `ds5_device_info` returned by enumeration. |
| Input | `ds5_poll_state`, `ds5_poll_state_timeout`, `ds5_try_poll_state` | Fills `ds5_state` with buttons, sticks, triggers, touch, IMU, battery, transport, and raw report bytes. Use the timeout or try variants in frame loops and UI code. |
| Capabilities | `ds5_get_capabilities` | Returns `ds5_capabilities.flags`; check feature flags before enabling UI or gameplay features. |
| LEDs | `ds5_set_lightbar`, `ds5_set_player_leds`, `ds5_set_mic_led` | Sets lightbar RGB, player LED mask, and mic LED mode. |
| Rumble/haptics | `ds5_set_rumble`, `ds5_set_haptic_pattern`, `ds5_reset_feedback` | Classic rumble, a timed haptic helper, and a one-call reset for SDK-managed rumble, triggers, and mic LED. |
| Adaptive triggers | `ds5_trigger_effect_*`, `ds5_set_trigger_effect` | Build off, constant resistance, section resistance, weapon, and vibration effects, then send them to L2 or R2. |
| Raw reports | `ds5_send_raw_output_report` | Advanced escape hatch for protocol experiments. |
| Audio | `ds5_audio_enumerate_endpoints`, `ds5_audio_play_pcm`, `ds5_audio_capture_start`, `ds5_audio_capture_stop` | Uses explicit Windows audio endpoint IDs and does not change the system default audio device. |

The C++ wrapper is declared in `include/dualsense/dualsense.hpp`.

- `DualSense::Context` owns `ds5_context`.
- `DualSense::Controller` owns `ds5_device`.
- `DualSense::Error` is thrown when a wrapped C call fails.
- `DualSense::runtimeVersion()` and `DualSense::runtimeVersionString()` expose runtime SDK version details.
- `Controller::haptics()` exposes `rumble` and `pattern` for classic vibration. For USB waveform haptics, call `controller.haptics().playAsync(stereo, frames)`, then `playing()` or `stop()` on the same helper. Each frame is a left/right pair of signed 16-bit samples at 48 kHz. The SDK copies the clip. Stop rumble first with `rumble(0, 0)`. Speaker playback can run independently.
- C equivalents are `ds5_play_haptics_pcm_async`, `ds5_haptics_status` and `ds5_stop_haptics`. Check status even after a successful start. Windows must expose four channels at 48 kHz on this controller, otherwise status returns `DS5_E_DEVICE_CAPABILITY`. Feedback reset also stops waveform haptics.
- `Controller::triggers()` exposes `setEffect`, `setResistance`, and `off`.
- The wrapper also exposes lightbar, player LEDs, mic LED, raw output, capabilities, capability checks, state polling, audio endpoint enumeration/playback, capture lifetime, and feedback reset helpers.

For C structs that contain `size` and `version`, prefer the SDK initializer helpers before passing the struct to the library:

```c
ds5_state state;
ds5_state_init(&state);
```

The SDK validates `version == DS5_STRUCT_VERSION` for public input structs. This catches stale bindings and partially initialized structs early.

For continuous haptics, call `controller.haptics().stream(render, userData)` or `ds5_haptics_stream_start`. The audio worker requests at most 480 stereo frames per callback. Fill the left/right PCM16 pairs and return the number of frames written. Return zero to finish, or fill with zeros to keep the stream alive. Avoid blocking or calling the SDK in the callback. Clips and streams share the haptic output.

The worker keeps the `userData` pointer after `stream()` returns. Keep the object it points to alive until playback finishes or `stop()` (`ds5_stop_haptics` in C) returns. If you pass a local variable's address, stop the stream before leaving its scope.

### USB input events

Run `samples/usb_events.cpp` to try reconnection and input. The default mode reads input only. Use Triangle to reset orientation and Options or Ctrl+C to exit.

```powershell
cmake --build build-vs2026 --config Release --target usb_events
.\build-vs2026\Release\usb_events.exe --once
.\build-vs2026\Release\usb_events.exe
```

`--once` exits after one report or a five-second wait. With `--effects`, Cross starts a one-second haptics stream, Square plays a short tone through connected headphones or the speaker, and holding R1 enables lights and trigger resistance. With `--mic`, holding Create captures microphone frames and counts them without saving audio. Release all buttons after reconnecting before starting an effect or capture.

Use `auto pad = DualSense::Controller::watchUsb(context);` to start without a controller. Optionally pass `&info` from enumeration to choose a specific device. In C use `ds5_usb_session_create`, `ds5_usb_session_poll` and `ds5_usb_session_destroy`. Poll on one thread. Only `DS5_EVENT_INPUT` has a valid snapshot. Wait for `DS5_EVENT_CONNECTED` before using outputs. On `DS5_EVENT_DISCONNECTED`, discard borrowed handles and trigger/haptics helpers and stop any separate capture. Reacquire helpers after reconnect. Outputs and capture are never replayed automatically.

While offline, polls rescan USB at most once per 250 ms on the calling thread. The timeout limits input waiting, excluding enumeration and callback time. Matching uses model and serial number when available, otherwise the same HID path. Without a serial number use the same port. Another identical controller on that path may be indistinguishable.

Call `pad.pollEvent(timeoutMs, callback)` or `ds5_poll_event` from one input loop. Each report delivers a `ds5_event` on the calling thread. Read `state`, `pressed`, `released`, `gesture` and `jack_flags` together. The first frame treats held buttons as pressed. A timeout returns `false` in C++ or `DS5_E_TIMEOUT` in C without a callback. For a game loop use zero timeout and drain pending reports. Copy any values needed later. Do not also poll state or process gestures separately for the same device.

### USB triggers, motion, touch and speaker

Pass every report, including releases, to `controller.gesture(state)` or `ds5_get_gesture` once per controller. A tap fires on release within 250 ms. A hold fires once at 500 ms. Both allow 64 touch units of movement. A swipe fires after 240 units on its dominant axis, including after a hold. Continuing in the same direction produces no repeats. Change direction or lift to start a new swipe. A second finger, contact ID change or gap over 100 ms cancels tracking until release. Use `touchpad(state)` for both contacts.

With an open USB `controller`, use `controller.leftTrigger().resistance(0.3f)` or `controller.rightTrigger().vibration(0.25f, 24)`. Call `controller.triggers().off()` to release both. Positions and forces in these C++ helpers range from 0 to 1. `section` and `breakpoint` take start, end and force. `curve` takes ten force values in travel order. The C equivalents use 0–255 with `ds5_set_trigger_effect` and `ds5_set_trigger_curve`.

Pass the same USB snapshot to `controller.gyroDps(state)` and `controller.touchpad(state)`. The first gyro call reads factory calibration. Each active contact has an ID and normalized coordinates from the top left. C callers use `ds5_get_gyro_dps` and `ds5_touch_coordinates`.

Call `controller.orientation(state)` for each USB report in order. It returns a unit quaternion `{w, x, y, z}` relative to the first sample. Hold still for the first reading. The SDK combines calibrated angular rates and gravity, ignores duplicate timestamps and skips integration across gaps over 100 ms. Rotation about gravity can drift. Call `controller.resetOrientation()` to use the next sample as zero. C callers use `ds5_get_orientation` and `ds5_reset_orientation`.

`controller.playSpeakerAsync(samples, count)` copies mono 48 kHz signed 16-bit PCM and returns after starting a worker. Count samples, not bytes. Check `speakerPlaying()` for completion or playback errors. Call `stopSpeaker()` before replacing an active clip. Closing the controller joins the worker. C equivalents are `ds5_play_speaker_pcm_async`, `ds5_speaker_status` and `ds5_stop_speaker`.

`controller.playSpeaker(samples, count)` and `ds5_play_speaker_pcm` block until playback finishes. Both modes select the matching USB speaker, route audio away from the headphone jack and set the controller's speaker level. Windows volume and mute remain unchanged.

### Minimal C Example

```c
#include <dualsense/dualsense.h>
#include <stdio.h>

int main(void) {
  ds5_context* context = NULL;
  if (ds5_init(&context) != DS5_OK) {
    puts(ds5_get_last_error());
    return 1;
  }

  uint32_t count = 0;
  ds5_result result = ds5_enumerate(context, NULL, 0, &count);
  if (result != DS5_OK && result != DS5_E_INSUFFICIENT_BUFFER) {
    puts(ds5_get_last_error());
    ds5_shutdown(context);
    return 1;
  }

  printf("DualSense controllers found: %u\n", count);
  ds5_shutdown(context);
  return 0;
}
```

The repository version of this example is `samples/c_api_sample.c`.

### Combined USB feedback

Build this branch and use its matching headers and library. The published v0.5.0 binary predates this API. For a USB device already opened by the caller, the following C function sends one complete report.

```c
ds5_result start_feedback(ds5_device* device) {
  ds5_feedback frame;
  ds5_feedback_init(&frame);
  frame.lightbar_b = 255;
  frame.left_rumble = 32;
  frame.right_rumble = 64;
  ds5_trigger_effect_section_resistance(&frame.left_trigger, 32, 190, 72);
  ds5_trigger_effect_weapon(&frame.right_trigger, 64, 170, 128);
  return ds5_set_feedback(device, &frame);
}
```

Check the result before continuing. RGB, motors and trigger parameters use bytes (0–255). Player LEDs use a five-bit mask. A frame replaces every field, including custom trigger curves. Use a single setter to change just one channel. A failed frame leaves the cached state unchanged. Bluetooth output is unsupported. Stop waveform haptics before requesting nonzero classic rumble.

The call waits for one HID write, without a duration timer. At the end of the effect call `ds5_reset_feedback(device)` to stop haptics, rumble, triggers and the mic LED while retaining lightbar and player LEDs. To turn those lights off too, submit a fresh initialized frame. The legacy `ds5_set_haptic_pattern` blocks for positive durations and leaves rumble active for a zero duration.

### Minimal C++ Example

```cpp
#include <dualsense/dualsense.hpp>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  try {
    DualSense::Context context;
    auto pad = DualSense::Controller::openFirstUsb(context);
    using Triggers = DualSense::Controller::Triggers;
    DualSense::Feedback frame;
    frame.lightbar(0, 64, 255).rumble(32, 64)
        .leftTrigger(Triggers::sectionResistance(32, 190, 72))
        .rightTrigger(Triggers::weapon(64, 170, 128));
    pad.setFeedback(frame);
    // Standalone demo only. In a game, clear the frame in a later update.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    pad.setFeedback({});
  } catch (const DualSense::Error& error) {
    std::cerr << error.what() << "\n";
    return 1;
  }
  return 0;
}
```

The repository version of this example is `samples/cpp_sample.cpp`.

### Asynchronous rumble

Use a controller opened over USB and keep it alive while playing. The development build adds classic two-motor effects. These calls are independent examples, one per gameplay event.

```cpp
void onShot(DualSense::Controller& pad) {
  pad.playEffect(DS5_EFFECT_PISTOL, 180);
}

void onImpact(DualSense::Controller& pad) {
  pad.rumbleAsync(80, 120, 100);
}

void onReload(DualSense::Controller& pad) {
  pad.playEffect({{0, 55, 90}, {40, 0, 0}, {190, 0, 0}, {200, 90, 120}, {260, 0, 0}});
}
```

Check `pad.effectPlaying()` from your loop to surface asynchronous errors. Call `pad.stopEffect()` to stop classic rumble while preserving LEDs and triggers. A short pulse may finish before the next frame. The matching C calls return `ds5_result`.

```c
ds5_result on_reload(ds5_device* device) {
  const ds5_rumble_keyframe keys[] = {
    {0, 55, 90}, {40, 0, 0}, {190, 0, 0}, {200, 90, 120}, {260, 0, 0}
  };
  return ds5_play_rumble_sequence(device, keys, 5);
}
```

| Operation | C | Web after USB authorization |
| --- | --- | --- |
| Pulse | `ds5_rumble_async(device, 80, 120, 100)` | `sdk.rumbleAsync(80, 120, 100)` |
| Preset | `ds5_play_effect(device, DS5_EFFECT_PISTOL, 180)` | `sdk.playEffect('pistol', 180)` |
| Custom | `ds5_play_rumble_sequence(device, keys, count)` | `sdk.playEffect([[0,80,120],[100,0,0]])` |
| Status | `ds5_effect_status(device, &playing)` | `sdk.effectPlaying` |
| Stop | `ds5_stop_effect(device)` | `await sdk.stopEffect()` |

Preset names are `pistol`, `rifle`, `core`, `switch`, `reload`, `empty`, `explosion`, `heartbeat`, `engine` and `rain`. C uses the corresponding uppercase `DS5_EFFECT_*` constants. The first six use the Range envelopes before intensity, charge or hit adjustments. Each plays once. Start at moderate strength, for example 128 out of 255.

- Supply 2–64 copied keys in the form `[milliseconds, left, right]`. Times start at zero and strictly increase. Motor strengths are bytes and the final pair must be zero. Varying segments interpolate linearly, targeting 8 ms intervals. Scheduling and HID latency can skip samples.
- A new effect replaces the current one. Manual rumble, a full feedback frame or reset also supersedes it. Configure lights and triggers first. Native individual light and trigger setters can be used during playback. Stop classic rumble before starting a waveform stream and vice versa.
- Native starts return on acceptance. Each participating device lazily starts one worker that sleeps when idle. A duration-only pulse starts when the worker can dispatch it. Presets and custom sequences follow elapsed time since submission. Stop can wait for a pending write. Close joins the worker and attempts to silence an active effect before releasing the device. Stop using the handle before closing it.
- Web playback returns a promise. It resolves to `true` on completion or `false` on cancellation, replacement or disconnect. Handle rejections, for example `void sdk.playEffect('reload').catch(console.error)`. Blur and page hiding request a stop. Unplugging or destroying a tab can prevent delivery of the last report.
- Web writes share one queue. A failed write rejects the batch and requests a neutral frame, clearing lights and triggers too. If the reset also fails the SDK closes the connection. Check `sdk.usb` before retrying.

### Feature Matrix

| Feature | USB | Bluetooth | Notes |
| --- | --- | --- | --- |
| Device enumeration | Yes | Limited | Bluetooth devices can be reported as reduced capability. |
| Open device for input polling | Yes | Limited | Bluetooth open depends on Windows exposing a readable HID path. |
| Open device for v1 output control | Yes | No | v1 returns `DS5_E_UNSUPPORTED_TRANSPORT` for Bluetooth output APIs. |
| Buttons, sticks, triggers | Yes | Limited | USB and short Bluetooth input reports are parsed. |
| D-pad | Yes | Limited | Reported through `ds5_state.dpad`. |
| Touchpad | Yes | Extended reports only | Exposed as two `ds5_touch_point` entries when available. |
| Gyro/accelerometer | Yes | Extended reports only | Exposed in `ds5_state.gyro_*` and `accel_*`. |
| Battery | Yes | Extended reports only | Exposed as `battery_percent`; charging state is not modeled in v1. |
| Lightbar | Yes | No for v1 Bluetooth | `ds5_set_lightbar`. |
| Player LEDs | Yes | No for v1 Bluetooth | `ds5_set_player_leds`; mask selects LEDs. |
| Mic LED | Yes | No for v1 Bluetooth | `DS5_MIC_LED_OFF`, `ON`, or `PULSE`. |
| Classic rumble | Yes | No for v1 Bluetooth | `ds5_set_rumble`. |
| Haptic pattern helper | Yes | No for v1 Bluetooth | `ds5_set_haptic_pattern`. |
| Adaptive triggers | Yes | No for v1 Bluetooth | `ds5_set_trigger_effect`. |
| Raw output reports | Yes | No for v1 Bluetooth | Advanced use only. |
| Speaker playback | Yes, via Windows audio endpoint | Not in v1 scope | Use explicit endpoint ID from `ds5_audio_enumerate_endpoints`. |
| Microphone capture | Yes, via Windows audio endpoint | Not in v1 scope | `auto mic = controller.microphone(callback, userData)` or `ds5_microphone_start` selects the USB controller input. |
| Headset jack routing | Requires USB input reports | Not in v1 scope | After polling, `controller.jack()` reports headphones, external mic and mic mute. Use `playHeadphonesAsync(stereo, frames)` for 48 kHz PCM16 left/right pairs. |

### Diagnostic and Demo Commands

After building, run these from the repository root. Adjust `Debug` and the build directory if you used another generator or configuration.

List controllers and audio endpoints:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe
```

Run a short output test on the first controller:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --test
```

Print opened-device capabilities:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --capabilities
```

Poll input reports:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --poll 180
```

Play a tone on the first matching render endpoint:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --tone 1500
```

Play a PCM 16-bit WAV file on the first matching render endpoint:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --play-wav .\build-vs2026\Debug\narration_dualsense.wav
```

Keep polling during headphone playback to detect removal. The C functions are `ds5_get_jack_status` and `ds5_play_headphones_pcm_async`. Missing headphones return `DS5_E_NOT_FOUND`. Headphones share the speaker slot, including `speakerPlaying()` and `stopSpeaker()`. Windows defaults and levels stay unchanged.

For in-app capture, request microphone permission first. Keep the object returned by `controller.microphone(callback, userData)` alive for the session. The callback receives 48 kHz mono PCM16, including silent frames. Its buffer expires on return. Use `mic.check()` to detect a disconnected endpoint. Destroy the object outside the callback before closing the controller. In C use `ds5_audio_capture_status` and `ds5_audio_capture_stop`. The controller helper fails if the matching input is unavailable. Only the generic `ds5_audio_capture_start` uses the system default for an empty endpoint ID.

Capture from the first matching microphone endpoint for one second:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --capture 1000
```

Send a known USB raw output reset report:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --raw-output-reset
```

Run the ship demo:

```powershell
.\build-vs2026\Debug\dualsense_ship_demo.exe
```

The ship demo also supports XInput and keyboard fallback. See `docs/ship-demo-test-steps.md` for its controls and verification steps.

### Hardware Notes

- USB is the expected connection for the full feature set. Use a data-capable USB cable, not a charge-only cable.
- If enumeration works but output features fail, confirm the controller is connected over USB and not Bluetooth.
- Bluetooth support in v1 is intentionally conservative: discovery and input polling may work, but full output control is not enabled.
- Audio is handled through Windows MMDevice/WASAPI endpoints. The controller speaker, microphone, and headset jack appear as Windows audio endpoints when the OS and device expose them.
- The library never changes the Windows default playback or recording device. Select endpoint IDs explicitly.
- If the speaker or microphone does not appear, check Windows sound settings, privacy microphone permission, device firmware, and cable/port quality.
- Firmware updates are outside the library. Use Sony PlayStation Accessories for firmware maintenance.

### Error Handling Checklist

- Check every `ds5_result`.
- Log `ds5_get_last_error()` on failure.
- Initialize `size` and `version` fields before passing structs to the library.
- Check capability flags before using optional features.
- Use `ds5_reset_feedback` before exiting gameplay or diagnostics. It clears SDK-managed rumble, adaptive triggers, and mic LED; it does not undo arbitrary protocol state sent through `ds5_send_raw_output_report`.
- Close devices before shutting down the context.

## 中文

本组件库提供 Windows 平台的 C API，以及一层轻量 C++ RAII 封装，用于发现、打开、读取和控制 Sony PlayStation 5 DualSense 手柄。v1 的完整能力目标是 Windows 10/11 + USB 连接的 DualSense 手柄。

### 支持环境

- 平台：Windows 10/11。
- 构建系统：CMake 3.24 或更新版本。
- 编译器：MSVC，或 CMake 支持的其他 Windows C/C++ 工具链。
- 手柄：Sony PS5 DualSense。
- 推荐连接：USB。Bluetooth 可能可以枚举出来，并且在 Windows 暴露可读 HID 路径时可用于输入轮询，但 v1 不实现 Bluetooth 输出控制。

### 构建

使用 Visual Studio 生成器：

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 17 2022" -A x64
cmake --build build-vs2026 --config Debug
ctest --test-dir build-vs2026 -C Debug --output-on-failure
```

使用 NMake：

```powershell
cmake -S . -B build-nmake -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-nmake
ctest --test-dir build-nmake --output-on-failure
```

常用构建选项：

| 选项 | 默认值 | 含义 |
| --- | --- | --- |
| `DS5_BUILD_SHARED` | `ON` | 除静态库外，也构建 `dualsense.dll`。 |
| `DS5_BUILD_TESTS` | `ON` | 构建 `dualsense_tests`。 |
| `DS5_BUILD_SAMPLES` | `ON` | 构建 `c_api_sample`、`cpp_sample` 和 `usb_events`。 |
| `DS5_BUILD_TOOLS` | `ON` | 构建 `dualsense_diag` 和 `dualsense_ship_demo`。 |

### 安装和下游集成

把 SDK 安装到指定目录：

```powershell
cmake --install build-vs2026 --config Debug --prefix C:\SDKs\DualSense
```

在其它 CMake 项目中使用：

```cmake
find_package(DualSense CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE DualSense::dualsense_static)
```

完整示例见 `docs/packaging.md` 和 `examples/cmake-consumer`。

### API 概览

C API 声明在 `include/dualsense/dualsense.h`。

| 范围 | 主要 API | 说明 |
| --- | --- | --- |
| 生命周期 | `ds5_init`, `ds5_shutdown` | 创建一个 context；所有设备和音频采集结束后再关闭。 |
| 版本/错误 | `ds5_get_version`, `ds5_get_version_string`, `ds5_result_to_string`, `ds5_get_last_error` | 查询运行时版本、转换结果码，并读取当前线程最近一次失败说明。 |
| 结构体辅助 | `ds5_*_init` helpers | 调用 SDK 前用 helper 初始化 public struct 的 `size` 和 `version`。 |
| 发现设备 | `ds5_enumerate` | 先用 `devices = NULL`、`capacity = 0` 调一次获得数量。 |
| 打开/关闭 | `ds5_open`, `ds5_close` | 打开枚举返回的 `ds5_device_info`。 |
| 输入 | `ds5_poll_state`, `ds5_poll_state_timeout`, `ds5_try_poll_state` | 填充 `ds5_state`，包含按钮、摇杆、扳机、触摸、IMU、电量、传输类型和原始 report。游戏循环和 UI 代码优先使用 timeout 或 try 版本。 |
| 能力 | `ds5_get_capabilities` | 返回 `ds5_capabilities.flags`；启用 UI 或玩法特性前应检查能力标记。 |
| 灯光 | `ds5_set_lightbar`, `ds5_set_player_leds`, `ds5_set_mic_led` | 设置光条 RGB、玩家灯 mask、麦克风灯模式。 |
| 震动/触觉 | `ds5_set_rumble`, `ds5_set_haptic_pattern`, `ds5_reset_feedback` | 经典 rumble、按时长播放的 haptic 辅助函数，以及一次性清理 SDK 管理的 rumble、扳机和麦克风灯。 |
| 自适应扳机 | `ds5_trigger_effect_*`, `ds5_set_trigger_effect` | 先构造关闭、恒定阻力、区间阻力、武器感或震动 effect，再发送到 L2 或 R2。 |
| 原始 report | `ds5_send_raw_output_report` | 给协议实验使用的高级逃生口。 |
| 音频 | `ds5_audio_enumerate_endpoints`, `ds5_audio_play_pcm`, `ds5_audio_capture_start`, `ds5_audio_capture_stop` | 使用明确的 Windows 音频 endpoint id，不会修改系统默认音频设备。 |

C++ 封装声明在 `include/dualsense/dualsense.hpp`。

- `DualSense::Context` 持有 `ds5_context`。
- `DualSense::Controller` 持有 `ds5_device`。
- 被封装的 C 调用失败时抛出 `DualSense::Error`。
- `DualSense::runtimeVersion()` 和 `DualSense::runtimeVersionString()` 暴露运行时 SDK 版本。
- `Controller::haptics()` 的 `rumble` 和 `pattern` 控制普通震动。USB 波形触觉用 `controller.haptics().playAsync(stereo, frames)`，通过同一对象的 `playing()` 和 `stop()` 查询、停止。每帧包含左、右两个有符号 16 位采样值，采样率 48 kHz。SDK 会复制数据。请先用 `rumble(0, 0)` 停止普通震动。扬声器可独立播放。
- 对应 C 接口为 `ds5_play_haptics_pcm_async`、`ds5_haptics_status`、`ds5_stop_haptics`。启动成功后仍要查询状态。如果 Windows 没有为这只手柄提供 48 kHz 四声道格式，状态会返回 `DS5_E_DEVICE_CAPABILITY`。重置反馈也会停止波形触觉。
- `Controller::triggers()` 提供 `setEffect`、`setResistance` 和 `off`。
- 这层封装还提供光条、玩家灯、麦克风灯、raw output、能力查询、能力检查、状态轮询、音频 endpoint 枚举/播放、采集生命周期和反馈复位辅助函数。

带有 `size` 和 `version` 的 C 结构体，在传给库之前优先用 SDK initializer helper 初始化：

```c
ds5_state state;
ds5_state_init(&state);
```

SDK 会校验 public input struct 的 `version == DS5_STRUCT_VERSION`，这样可以更早发现过期 binding 或未完整初始化的结构体。

### USB 输入事件

`samples/usb_events.cpp` 演示输入与自动重连。示例默认只读。按 △ 重新定零姿态，按 Options 或 Ctrl+C 退出。

```powershell
cmake --build build-vs2026 --config Release --target usb_events
.\build-vs2026\Release\usb_events.exe --once
.\build-vs2026\Release\usb_events.exe
```

`--once` 读取一帧后退出，最长等待约 5 秒。添加 `--effects` 后，按 × 播放一秒触觉流，按 □ 从已连接的耳机或内置扬声器播放短音，按住 R1 开启灯光和扳机阻力。添加 `--mic` 后，按住 Create 才会采集麦克风音频，只统计帧数，不保存音频。重连后先松开所有按键，再触发反馈或采集。

```cpp
DualSense::Context context;
auto pad = DualSense::Controller::watchUsb(context);
bool running = true;
while (running) {
  pad.pollEvent(16, [&](const ds5_event& event) {
    if (event.type != DS5_EVENT_INPUT) return;
    if (event.pressed & DS5_BUTTON_OPTIONS) running = false;
    if (event.gesture == DS5_GESTURE_TAP) pad.resetOrientation();
    const auto pose = pad.orientation(event.state);
    // 在这里将 pose 交给应用。
  });
}
```

用 `auto pad = DualSense::Controller::watchUsb(context);` 可以在没有手柄时启动。要指定手柄，可将枚举得到的 `&info` 作为第二个参数。C 接口为 `ds5_usb_session_create`、`ds5_usb_session_poll`、`ds5_usb_session_destroy`。在同一线程轮询。只有 `DS5_EVENT_INPUT` 携带有效快照。收到 `DS5_EVENT_CONNECTED` 后再调用输出。收到 `DS5_EVENT_DISCONNECTED` 后丢弃借用的句柄和扳机、触觉辅助对象，停止单独创建的采集。重连后重新获取辅助对象，SDK 不会自动恢复输出或开启麦克风。

离线时在调用线程上每 250 毫秒最多扫描一次。超时只限制输入等待，不包含设备枚举和回调耗时。按型号和序列号匹配，缺少序列号时退回到相同的 HID 路径，建议插回原 USB 口。同型号手柄共用该路径时可能无法区分。

在一个输入循环里调用 `pad.pollEvent(timeoutMs, callback)` 或 `ds5_poll_event`。每帧在调用线程回调一次，直接读取事件的 `state`、`pressed`、`released`、`gesture` 和 `jack_flags`。首帧已按住的按键计作按下。超时不触发回调，C++ 返回 `false`，C 返回 `DS5_E_TIMEOUT`。游戏循环可用零超时读完积压的报文。需要保留的数据请自行复制。同一设备不要再单独轮询状态或重复识别手势。

### USB 扳机、陀螺仪、触摸板和扬声器

打开 USB 手柄后，调用 `controller.leftTrigger().resistance(0.3f)` 设置左侧阻力，或用 `controller.rightTrigger().vibration(0.25f, 24)` 设置右侧振动。用 `controller.triggers().off()` 解除两侧效果。C++ 快捷方法的位置和力度范围为 0–1。`section` 和 `breakpoint` 依次接收起点、终点、力度，`curve` 按行程顺序接收十个力度值。C 接口 `ds5_set_trigger_effect` 和 `ds5_set_trigger_curve` 使用 0–255。

同一帧可以同时传给 `controller.gyroDps(state)` 和 `controller.touchpad(state)`。首次读取角速度时会查询出厂校准数据，单位为度/秒。触点以左上角为原点，坐标范围为 0–1，使用前检查 `active`。对应的 C 接口为 `ds5_get_gyro_dps` 和 `ds5_touch_coordinates`。

持续触觉用 `controller.haptics().stream(render, userData)` 或 `ds5_haptics_stream_start`。音频线程每次请求最多 480 帧，按左右交错顺序填入 48 kHz PCM16，返回实际写入的帧数。返回 0 表示结束，暂时无需振动时填零并返回帧数。回调内不要阻塞或调用 SDK。触觉片段与触觉流共用一个播放通道。

`stream()` 返回后，音频线程仍会使用 `userData` 指针。请等播放结束，或等 `stop()`（C 接口为 `ds5_stop_haptics`）返回后，再释放该指针指向的对象。如果传入局部变量的地址，请在离开作用域之前停止触觉流。

每只手柄每帧调用一次 `controller.gesture(state)` 或 `ds5_get_gesture`，包括抬手帧。轻点在 250 毫秒内抬手时触发，长按满 500 毫秒触发一次，两者允许移动 64 个原始坐标单位。沿主方向移动 240 个单位即触发滑动，长按后也可以直接滑动。同方向持续移动不会重复触发，换向或抬手后可以再次触发。出现第二根手指、触点 ID 改变或帧间隔超过 100 毫秒会暂停识别直到抬手。双指坐标仍可通过 `touchpad(state)` 读取。

按顺序将每帧 USB 输入传给 `controller.orientation(state)`，返回相对首帧的单位四元数 `{w, x, y, z}`。首帧尽量保持静止。SDK 根据校准后的角速度和重力估算姿态，忽略重复时间戳，帧间隔超过 100 毫秒时跳过该段积分。绕重力方向旋转可能漂移，调用 `controller.resetOrientation()` 后用下一帧重新定零。对应 C 接口为 `ds5_get_orientation` 和 `ds5_reset_orientation`。

`controller.playSpeakerAsync(samples, count)` 复制 48 kHz 单声道有符号 16 位 PCM 并启动后台播放，长度按采样点计。用 `speakerPlaying()` 检查播放状态和错误，更换正在播放的片段前调用 `stopSpeaker()`。关闭手柄会等待后台线程退出。对应 C 接口为 `ds5_play_speaker_pcm_async`、`ds5_speaker_status` 和 `ds5_stop_speaker`。

`controller.playSpeaker(samples, count)` 和 `ds5_play_speaker_pcm` 等待播放结束才返回。两种模式都匹配同一只 USB 手柄，将音频从耳机孔切到内置扬声器并设置手柄扬声器电平，保留 Windows 音量和静音设置。

### 最小 C 示例

```c
#include <dualsense/dualsense.h>
#include <stdio.h>

int main(void) {
  ds5_context* context = NULL;
  if (ds5_init(&context) != DS5_OK) {
    puts(ds5_get_last_error());
    return 1;
  }

  uint32_t count = 0;
  ds5_result result = ds5_enumerate(context, NULL, 0, &count);
  if (result != DS5_OK && result != DS5_E_INSUFFICIENT_BUFFER) {
    puts(ds5_get_last_error());
    ds5_shutdown(context);
    return 1;
  }

  printf("DualSense controllers found: %u\n", count);
  ds5_shutdown(context);
  return 0;
}
```

仓库内对应示例是 `samples/c_api_sample.c`。

### 组合 USB 反馈

请使用当前源码构建的头文件和配套库。已发布的 v0.5.0 二进制文件没有新增符号。上面的 [C 示例](#combined-usb-feedback) 接收已打开的 USB 设备。先调用 `ds5_feedback_init` 初始化，再填入灯光、震动和左右扳机参数，最后调用 `ds5_set_feedback` 并检查返回值。

RGB、左右震动、扳机位置和力度使用 0–255。玩家灯只使用低五位。一次提交会替换所有通道，包括自定义扳机曲线。只改一个通道时继续使用原有单项接口。提交失败不会覆盖原缓存。蓝牙不支持输出。启动普通震动前需要先停止波形触觉。

组合接口同步等待一次 HID 写入，不负责定时停止。效果结束时，`ds5_reset_feedback` 停止波形触觉、震动、扳机和麦克风灯，保留灯条与玩家灯。需要连灯光一起关闭时再发送新初始化的空帧。旧接口 `ds5_set_haptic_pattern` 在时长大于零时阻塞调用线程，时长为零时保持震动。

### 最小 C++ 示例

```cpp
#include <dualsense/dualsense.hpp>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
  try {
    DualSense::Context context;
    auto pad = DualSense::Controller::openFirstUsb(context);
    using Triggers = DualSense::Controller::Triggers;
    DualSense::Feedback frame;
    frame.lightbar(0, 64, 255).rumble(32, 64)
        .leftTrigger(Triggers::sectionResistance(32, 190, 72))
        .rightTrigger(Triggers::weapon(64, 170, 128));
    pad.setFeedback(frame);
    // 仅用于独立演示。游戏中应在后续更新时清空反馈，避免阻塞主线程。
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    pad.setFeedback({});
  } catch (const DualSense::Error& error) {
    std::cerr << error.what() << "\n";
    return 1;
  }
  return 0;
}
```

仓库内对应示例是 `samples/cpp_sample.cpp`。

### 异步震动

开发版接入 USB 后，在游戏事件中调用以下任一接口即可，控制器对象要活到播放结束。

- 手枪预设用 `pad.playEffect(DS5_EFFECT_PISTOL, 180)`，普通脉冲用 `pad.rumbleAsync(80, 120, 100)`，第三个参数是毫秒。
- 自定义效果用 `pad.playEffect({{0, 80, 120}, {40, 30, 50}, {100, 0, 0}})`。每一帧依次填写毫秒、左右强度。可传 2 到 64 帧，时间从零严格递增，强度范围为 0–255，最后一帧两侧均为零。SDK 复制数据并线性插值，调度延迟时跳过过期采样。
- 新效果替换旧效果。先设置组合反馈，再播放震动。单独改灯光和扳机可保留当前效果。手动设置震动、提交新整帧或复位会取代旧效果。波形触觉和兼容震动互斥。
- 启动成功表示请求已接受。原生定时脉冲从工作线程可写入时开始计时，预设和自定义序列从提交时开始计时。循环内调用 `pad.effectPlaying()` 获取状态和异步错误。调用 `pad.stopEffect()` 停止普通震动并保留灯光和扳机，可能需要等待当前写入结束。关闭设备会等待播放线程退出。
- Web 端可用 `void sdk.playEffect('reload', 160).catch(console.error)`。自然结束返回 `true`，被替换、取消或断连返回 `false`。失焦或隐藏时请求停止。完整预设名和 C 接口见[对照表](#asynchronous-rumble)。
- Web 写入共用一个队列。写入失败时，同批请求会收到错误，SDK 会尝试清空震动、灯光和扳机。复位也失败时自动断开，重试前请检查 `sdk.usb`。

真机体验可运行 `.\build-vs2026\Release\usb_events.exe --effects`。R2 播放手枪，L1 播放换弹，○ 停止普通震动。按住 R1 可同时体验灯光和扳机。× 切到一秒波形触觉，期间忽略上述普通震动按键。按 Options 退出。

### 功能矩阵

| 功能 | USB | Bluetooth | 说明 |
| --- | --- | --- | --- |
| 设备枚举 | 支持 | 有限支持 | Bluetooth 设备可能以降级能力被报告。 |
| 打开设备用于输入轮询 | 支持 | 有限支持 | Bluetooth 打开取决于 Windows 是否暴露可读 HID 路径。 |
| 打开设备用于 v1 输出控制 | 支持 | 不支持 | Bluetooth 输出 API 返回 `DS5_E_UNSUPPORTED_TRANSPORT`。 |
| 按钮、摇杆、扳机 | 支持 | 有限支持 | 已解析 USB 和 Bluetooth 短输入 report。 |
| 方向键 | 支持 | 有限支持 | 通过 `ds5_state.dpad` 返回。 |
| 触摸板 | 支持 | 仅扩展 report | 可用时返回两个 `ds5_touch_point`。 |
| 陀螺仪/加速度计 | 支持 | 仅扩展 report | 通过 `ds5_state.gyro_*` 和 `accel_*` 返回。 |
| 电量 | 支持 | 仅扩展 report | 通过 `battery_percent` 返回；v1 不建模充电状态。 |
| 光条 | 支持 | v1 Bluetooth 不支持 | `ds5_set_lightbar`。 |
| 玩家灯 | 支持 | v1 Bluetooth 不支持 | `ds5_set_player_leds`；mask 选择灯位。 |
| 麦克风灯 | 支持 | v1 Bluetooth 不支持 | `DS5_MIC_LED_OFF`、`ON` 或 `PULSE`。 |
| 经典 rumble | 支持 | v1 Bluetooth 不支持 | `ds5_set_rumble`。 |
| haptic pattern 辅助 | 支持 | v1 Bluetooth 不支持 | `ds5_set_haptic_pattern`。 |
| 自适应扳机 | 支持 | v1 Bluetooth 不支持 | `ds5_set_trigger_effect`。 |
| 原始输出 report | 支持 | v1 Bluetooth 不支持 | 仅建议高级用途使用。 |
| 扬声器播放 | 支持，通过 Windows 音频 endpoint | 不在 v1 范围内 | 使用 `ds5_audio_enumerate_endpoints` 返回的明确 endpoint id。 |
| 麦克风采集 | 支持，通过 Windows 音频 endpoint | 不在 v1 范围内 | `auto mic = controller.microphone(callback, userData)` 或 `ds5_microphone_start` 匹配当前 USB 手柄。 |
| 耳机孔路由 | 需轮询 USB 输入 | 不在 v1 范围内 | 轮询后用 `controller.jack()` 读取耳机、外接麦克风及静音状态。用 `playHeadphonesAsync(stereo, frames)` 播放 48 kHz 左右交错 PCM16。 |

### 诊断和演示命令

以下命令从仓库根目录运行。如果你使用了其他构建目录或配置，请相应替换 `Debug` 和路径。

列出手柄和音频 endpoint：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe
```

对第一个手柄运行短暂输出测试：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --test
```

打印已打开设备的 capabilities：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --capabilities
```

轮询输入 report：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --poll 180
```

在第一个匹配的播放 endpoint 上播放测试音：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --tone 1500
```

在第一个匹配的播放 endpoint 上播放 PCM 16-bit WAV 文件：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --play-wav .\build-vs2026\Debug\narration_dualsense.wav
```

应用内采集前请先取得麦克风授权。保留 `controller.microphone(callback, userData)` 返回的对象，回调会收到含静音帧的 48 kHz 单声道 PCM16，缓冲区只在回调内有效。用 `mic.check()` 检查断连，在回调线程之外销毁采集对象，再关闭手柄。C 接口为 `ds5_audio_capture_status` 和 `ds5_audio_capture_stop`。找不到对应手柄输入时会报错。只有通用接口 `ds5_audio_capture_start` 在端点 ID 为空时使用系统默认设备。

耳机播放期间继续轮询输入以检测拔出。对应 C 接口为 `ds5_get_jack_status` 和 `ds5_play_headphones_pcm_async`。未插耳机时返回 `DS5_E_NOT_FOUND`。耳机和扬声器共用播放通道，通过 `speakerPlaying()` 和 `stopSpeaker()` 查询及停止，不修改系统默认设备或音量。

从第一个匹配的麦克风 endpoint 采集一秒：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --capture 1000
```

发送一个已知安全的 USB raw output reset report：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --raw-output-reset
```

运行飞船 demo：

```powershell
.\build-vs2026\Debug\dualsense_ship_demo.exe
```

飞船 demo 也支持 XInput 和键盘 fallback。具体控制和测试步骤见 `docs/ship-demo-test-steps.md`。

### 硬件注意事项

- USB 是完整功能集的预期连接方式。请使用能传数据的 USB 线，不要使用只能充电的线。
- 如果能枚举但输出特性失败，请确认手柄是 USB 连接，而不是 Bluetooth 连接。
- v1 对 Bluetooth 支持很保守：可能可以发现设备并轮询输入，但不会启用完整输出控制。
- 音频通过 Windows MMDevice/WASAPI endpoint 处理。手柄扬声器、麦克风和耳机孔在操作系统和设备暴露时会显示为 Windows 音频 endpoint。
- 本库不会修改 Windows 默认播放或录音设备。调用方需要明确选择 endpoint id。
- 如果扬声器或麦克风没有出现，请检查 Windows 声音设置、麦克风隐私权限、设备固件，以及线缆/USB 端口质量。
- 固件更新不属于本库范围。请使用 Sony PlayStation Accessories 维护固件。

### 错误处理清单

- 检查每个 `ds5_result`。
- 失败时记录 `ds5_get_last_error()`。
- 传入结构体前初始化 `size` 和 `version` 字段。
- 使用可选功能前检查 capability flags。
- 游戏或诊断程序退出前调用 `ds5_reset_feedback`。它会清理 SDK 管理的 rumble、自适应扳机和麦克风灯；不会撤销通过 `ds5_send_raw_output_report` 发送的任意协议状态。
- 关闭 device 后再关闭 context。
