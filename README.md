# DualSense C SDK

[MIT License](LICENSE)

Windows USB-first C SDK for Sony PlayStation 5 DualSense controllers.

## Web demos · 在线试玩

| [Play Firefly Camp · 萤火营地](https://herbertyeung.github.io/DualSense-C-SDK/) | [Play Range 07 · 射击训练场](https://herbertyeung.github.io/DualSense-C-SDK/shooting/) |
| :---: | :---: |
| [![Firefly Camp · 萤火营地](docs/images/firefly-camp.png)](https://herbertyeung.github.io/DualSense-C-SDK/) | [![Range 07 · 射击训练场](docs/images/range-07.png)](https://herbertyeung.github.io/DualSense-C-SDK/shooting/) |
| Keep the fire burning to launch three lanterns. · 控制火候，放飞三盏天灯。 | Hold R2 to charge, then release to shatter a target. · 按住 R2 蓄力，松开击碎靶子。 |

Play with a keyboard and mouse on GitHub Pages. Press **M** to switch scenes, **H** for controls, or **EN / 中文** to change language. For adaptive triggers, rumble and lights, plug in a DualSense and select **Connect USB** to authorize it in your browser. For controller audio, [run the Windows USB demo](#firefly-camp-and-orbit-arcade).

网页版支持键鼠试玩。按 **M** 切换场景，按 **H** 查看操作，点击 **EN / 中文** 切换语言。用数据线接好 DualSense，点击 **连接 USB** 并在浏览器中授权，即可启用扳机阻力、震动和灯光。体验手柄音频请[在 Windows 上运行 USB 演示](#萤火营地与星环射击)。

## SDK

This project provides a reusable C ABI, a small C++ RAII wrapper, diagnostic tools, samples, and a DirectX demo for exercising DualSense input, lightbar, player LEDs, microphone LED, rumble, adaptive triggers, controller audio endpoints, touchpad, and IMU data on Windows.

The SDK is currently a developer-preview release. The core USB paths are usable, but packaging, ABI policy, bindings, CI, and product-grade async I/O still need more hardening before a stable 1.0 release.

## English

### Scope

- Platform: Windows 10/11.
- Primary transport: USB.
- Reduced transport: Bluetooth input discovery/polling when Windows exposes a readable HID path.
- Library API: C ABI in `include/dualsense/dualsense.h`.
- C++ convenience layer: `include/dualsense/dualsense.hpp`.
- Diagnostics: `tools/dualsense_diag.cpp`.
- Interactive demos include [Firefly Camp and Orbit Arcade](samples/camp/) in the browser and the [DirectX ship](tools/dualsense_ship_demo.cpp).

### Features

- Enumerate and open DualSense controllers through Windows HID.
- Poll buttons, sticks, triggers, D-pad, touchpad, battery, gyro, accelerometer, and raw reports.
- Control lightbar RGB, player LEDs, microphone LED, rumble, and adaptive triggers over USB.
- Enumerate DualSense speaker/microphone endpoints through Windows MMDevice/WASAPI.
- Play PCM audio to the controller speaker endpoint and capture microphone PCM data.
- Use `dualsense_diag` for device, capability, input, output, raw report, speaker, and microphone checks.
- Use the DirectX ship demo as an integrated controller-feedback sample.

### Build And Test

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 17 2022" -A x64
cmake --build build-vs2026 --config Debug
ctest --test-dir build-vs2026 -C Debug --output-on-failure
```

List devices and audio endpoints:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe
```

Run the main output API test:

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --test
```

### Firefly Camp and Orbit Arcade

Connect one DualSense by USB. With the default samples enabled, run the following after configuring the build above.

```powershell
cmake --build build-vs2026 --config Release --target dualsense_camp
.\build-vs2026\Release\dualsense_camp.exe
```

The Windows executable embeds the page and opens it on a random loopback port. Use `--no-browser` to open the printed address yourself. Close the tab to end feedback and let the program exit after 60 seconds, or press Ctrl+C in its console. Open [index.html](samples/camp/index.html) directly for keyboard and mouse play without the SDK.

Hold the heat inside each gold band to release three lanterns. R2 fans the fire, L2 brings rain, × adds wood and ○ splashes water. Press Options or H for gestures, motion and feedback settings. R1 plays a chime. The microphone starts **off**. Confirm in the page to use the controller microphone. The SDK processes audio in memory and only sends a level to the page. Gentle breaths feed the fire, sustained strong ones put it out. Noise can also move the meter. Hold F to simulate a strong gust.

Select **Arcade** or press Create / M to switch scenes. The **EN / 中文** button switches language in both demos. Entering the arcade turns off microphone capture.

Aim with a stick, the touchpad or the mouse. Hold L2 for fine control and tilt adjustment. Fire with R2, Space or the mouse. Use L1 / R1 or keys 1–3 to switch between Single (cyan), Burst (purple, three shots) and Full auto (orange, hold to fire). Release the trigger after switching. Hit another ring within two seconds for a multiplier up to 9×.

### Use From Another CMake Project

Install the SDK, then point `CMAKE_PREFIX_PATH` at the install prefix:

```powershell
cmake --install build-vs2026 --config Debug --prefix C:\SDKs\DualSense
cmake -S examples\cmake-consumer -B build-consumer -DCMAKE_PREFIX_PATH=C:\SDKs\DualSense
cmake --build build-consumer --config Debug
```

In a downstream project:

```cmake
find_package(DualSense CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE DualSense::dualsense_static)
```

### Documentation

- `docs/user-guide.md`: build, API overview, feature matrix, diagnostics, and hardware notes.
- `docs/protocol-notes.md`: current USB/Bluetooth/HID/audio scope.
- `docs/ship-demo-test-steps.md`: DirectX demo verification steps.
- `docs/productization-plan.md`: current product-readiness assessment and development plan.
- `docs/packaging.md`: install layout and downstream CMake consumption.
- `docs/known-limitations.md`: current transport, audio, firmware, runtime, and testing limits.
- `docs/release-checklist.md`: build, package, consumer, and USB hardware release checks.
- `CHANGELOG.md`: public SDK version history.

### Productization Status

See `docs/productization-plan.md` for the detailed assessment. Short version: the code is already useful as a Windows USB DualSense SDK prototype, but it needs more API polish, packaging, test separation, async I/O, CI, and binding support before it should be called product-ready.

## 中文

### 项目定位

这是一个面向 Windows 的 USB 优先 DualSense C SDK，用于让普通 C/C++ 程序、游戏、工具或其它语言 binding 调用 PS5 DualSense 手柄能力。

当前项目处于 developer preview 阶段：USB 核心路径已经可用，已有 C ABI、C++ RAII 封装、诊断工具、示例和 DirectX 演示程序；但在稳定 1.0 发布前，还需要继续完善发布包、ABI 策略、语言绑定、CI、异步 I/O 和产品级文档。

### 当前范围

- 平台：Windows 10/11。
- 主要连接方式：USB。
- 降级支持：Bluetooth 在 Windows 暴露可读 HID 路径时可用于输入枚举/轮询，但 v1 不做完整输出控制。
- C API：`include/dualsense/dualsense.h`。
- C++ 封装：`include/dualsense/dualsense.hpp`。
- 诊断工具：`tools/dualsense_diag.cpp`。
- 交互演示包括网页版[萤火营地与星环射击](samples/camp/)和 [DirectX 飞船](tools/dualsense_ship_demo.cpp)。

### 已支持能力

- 通过 Windows HID 枚举和打开 DualSense 手柄。
- 读取按钮、摇杆、扳机、方向键、触摸板、电量、陀螺仪、加速度计和 raw report。
- USB 下控制光条 RGB、玩家灯、麦克风灯、rumble 和自适应扳机。
- 通过 Windows MMDevice/WASAPI 枚举 DualSense 扬声器和麦克风 endpoint。
- 向手柄扬声器播放 PCM 音频，并从麦克风采集 PCM 数据。
- 使用 `dualsense_diag` 检查设备、capabilities、输入、输出、raw report、扬声器和麦克风。
- 使用 DirectX 飞船 demo 作为完整的手柄输入和反馈集成示例。

### 构建和测试

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 17 2022" -A x64
cmake --build build-vs2026 --config Debug
ctest --test-dir build-vs2026 -C Debug --output-on-failure
```

列出手柄和音频 endpoint：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe
```

运行主要输出 API 测试：

```powershell
.\build-vs2026\Debug\dualsense_diag.exe --test
```

### 萤火营地与星环射击

用 USB 连接一只 DualSense。按上面的命令配置项目，保留默认开启的示例选项，再运行以下命令。

```powershell
cmake --build build-vs2026 --config Release --target dualsense_camp
.\build-vs2026\Release\dualsense_camp.exe
```

程序内置网页，启动时会在本机随机端口打开浏览器。加 `--no-browser` 可手动打开控制台显示的网址。关闭网页后手柄反馈停止，程序空闲 60 秒后退出。也可以在控制台按 Ctrl+C 退出。直接打开 [index.html](samples/camp/index.html) 可以用键鼠试玩。

把热度依次保持在三段金色区间，放飞天灯。R2 鼓风，L2 降雨，× 添柴，○ 泼水。按 Options 或 H 查看手势、体感和反馈设置。按 R1 听风铃。

麦克风默认关闭。在网页上确认开启后，SDK 仅在本机内存中分析手柄麦克风输入，传给页面的只有强度值。轻吹助燃，持续强吹能熄火，环境噪声也可能影响读数。按住 F 可以模拟强风。

点击 **星环射击** 或按 Create / M 切换场景。两个演示共用 **EN / 中文** 语言开关。进入射击场会关闭麦克风。

用摇杆、触摸板或鼠标瞄准。按住 L2 可减慢准星移动速度并倾斜手柄微调。按 R2、空格或鼠标左键发射。用 L1 / R1 或数字键 1–3 切换单发（青色）、三连发（紫色）、机枪（橙色，按住连射）。切换后先松开扳机再按。两秒内再次命中可叠加连击，最高 9 倍。

### 在其它 CMake 项目中使用

先安装 SDK，再让下游项目通过 `CMAKE_PREFIX_PATH` 找到安装目录：

```powershell
cmake --install build-vs2026 --config Debug --prefix C:\SDKs\DualSense
cmake -S examples\cmake-consumer -B build-consumer -DCMAKE_PREFIX_PATH=C:\SDKs\DualSense
cmake --build build-consumer --config Debug
```

下游项目中：

```cmake
find_package(DualSense CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE DualSense::dualsense_static)
```

### 文档

- `docs/user-guide.md`：构建、API 概览、功能矩阵、诊断命令和硬件说明。
- `docs/protocol-notes.md`：当前 USB/Bluetooth/HID/audio 范围。
- `docs/ship-demo-test-steps.md`：DirectX demo 验证步骤。
- `docs/productization-plan.md`：当前产品化评估和开发完善计划。
- `docs/packaging.md`：安装目录结构和下游 CMake 集成方式。
- `docs/known-limitations.md`：当前传输、音频、固件、运行时和测试限制。
- `docs/release-checklist.md`：构建、打包、consumer 和 USB 硬件发布检查。
- `CHANGELOG.md`：公开 SDK 版本历史。
