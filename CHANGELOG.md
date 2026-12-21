# Changelog

## Unreleased

## 0.7.0

- This preview combines the v0.6 and v0.7 milestones. Windows x64 and Web SDKs share the same ten rumble presets, generated from `config/rumble-presets.json`.
- Existing C functions remain available. Use matching 0.7 headers and libraries for the seven new C functions. Versioned CMake consumers should request `find_package(DualSense 0.7 CONFIG REQUIRED)`.
- Added asynchronous USB rumble pulses, ten presets and custom keyframes for C, C++ and Web. New effects replace earlier ones. Classic effects and waveform haptics are mutually exclusive. The existing timed pattern helper still blocks.
- Added R2, L1 and Circle controls to `usb_events --effects` for trying and stopping presets.
- Added `ds5_feedback_init` and `ds5_set_feedback` plus C++ `Feedback` and `Controller::setFeedback` to submit lights, classic rumble and both triggers in one USB report. Manual rumble, reset and complete frames supersede asynchronous effects. Individual light and trigger updates preserve them.
- Explicit stops now mark both zero motor values as valid, including effect completion and WebHID disconnect.
- Fixed diagonal D-pad input in the standard Gamepad fallback, the Arcade restart button and the disconnected Windows launcher prompt.

## 0.5.0

- Added a browser SDK that shares the C++ USB report codec with Windows through WebAssembly. Copy `dualsense.js` and `dualsense.wasm` into a web project to use it.
- Added standard Gamepad input to both online demos. Choose **Connect USB** in a WebHID browser for touch points, raw motion samples, battery status, lightbar, rumble and adaptive triggers.
- Updated the Windows SDK headers, runtime and CMake package to 0.5.0. The Windows C ABI is unchanged.
- CMake packages use `SameMinorVersion`. Use `find_package(DualSense 0.5 CONFIG REQUIRED)` when targeting 0.5. Requests for 0.4 continue to select the 0.4 series.

## 0.4.0

- Repackaged the Windows x64 SDK and standalone USB demo from the 0.3.0 preview with matching 0.4.0 headers, runtime and CMake metadata. The C ABI and hardware features are unchanged.
- Projects that request a specific CMake minor version should use `find_package(DualSense 0.4 CONFIG REQUIRED)` for this package.

## 0.3.0

- Added bilingual Firefly Camp and Orbit Arcade demos with keyboard and mouse play on GitHub Pages and USB feedback through the Windows launcher.
- Added USB input events, button transitions and automatic reconnection to the selected controller.
- Added calibrated gyro rates, relative orientation, two-finger coordinates and single-finger gestures.
- Added independent adaptive trigger effects, resistance curves and streaming stereo haptics.
- Added asynchronous speaker and headphone playback, jack status and microphone capture for the selected USB controller.
- Added installed CMake package files for `find_package(DualSense CONFIG REQUIRED)`.
- Added an external CMake consumer example under `examples/cmake-consumer`.
- Expanded the C# P/Invoke sample to enumerate, open, poll with timeout, try nonblocking polling, and reset feedback.
- Added packaging and downstream consumption documentation.
- Added a named-test harness and CTest labels for more actionable unit-test output.
- Named core input/output report offsets and added focused protocol layout comments.
- Shared PCM16 WAV parsing between diagnostics, the ship demo, and tests.
- Reduced ship-demo frame-loop CPU allocations for dynamic geometry and optimized target-lock filtering.
- Added known limitations and release checklist documentation.

## 0.2.0

- Added bounded input polling with `ds5_poll_state_timeout`.
- Added nonblocking input polling with `ds5_try_poll_state`.
- Added `DS5_E_TIMEOUT` result code.
- Added `ds5_reset_feedback` to clear SDK-managed rumble, adaptive triggers, and mic LED with one output report.
- Switched opened runtime HID handles to persistent overlapped input reads so timeout and try polling do not cancel a read on every call.
- Added file author headers to SDK and demo header files.

## 0.1.0

- Initial developer-preview SDK surface for Windows USB DualSense support.
- Added C ABI, C++ RAII wrapper, diagnostics, samples, WASAPI audio helpers, and DirectX ship demo.
