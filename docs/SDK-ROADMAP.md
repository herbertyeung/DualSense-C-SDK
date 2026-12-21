# DualSense SDK 开发路线图

基线为 v0.5.0 和合并 PR #6 后的 `main`（`7b06fe8`）。优先降低 Windows 和浏览器应用的接入成本，再扩展原生平台。以下版本是开发顺序，实际发布取决于测试和设备验收。旧版评估见 [productization-plan.md](productization-plan.md)。

## v0.6.0 开发者体验

分支为 `feature/sdk-0.6-developer-experience`。本轮的验收场景是接入一只 USB 手柄，读取输入，同时设置灯光、左右扳机和兼容震动，在错误或退出时停止反馈。

1. **Web SDK 和示例**。修复标准 Gamepad 斜向输入，验证八个方向、冲突按键、设备重连、授权过滤器和关闭设备。修复 Arcade 重开按钮和原生模式无手柄提示。浏览器接入示例覆盖重复连接、取消授权、写入失败及释放。
2. **原生 SDK**。沿用 `Controller::openFirstUsb` 和 `watchUsb`。新增 C 反馈结构、初始化器、一次提交的 C 函数和 C++ 封装。复用现有 USB 报告构造器，在同一设备锁内只提交一份报告。非法参数、蓝牙、音频触觉冲突和写入失败都不能污染缓存。保留已有单项设置函数、重置行为和 C ABI。
3. **文档和接入**。提供 C、C++ 和 Web 示例，说明数值范围、整帧替换与单项更新、阻塞行为和清理责任。验证安装后从独立 CMake 工程调用 SDK，说明 `SameMinorVersion` 版本约束。
4. **发布前验收**。Windows x64 Debug 和 Release 构建与 CTest，通过 Node 测试标准输入、WASM 编解码和模拟 WebHID。区分既有 WASM 与从源码重新构建的结果。真机另测 USB 组合反馈、连续更新、断开重连、停止和退出。按 [release-checklist.md](release-checklist.md) 检查后再更新版本号、打包和发布。

v0.6 的组合反馈接口保留同步语义。v0.7 的异步接口单独提供，旧应用仍可使用原有 API。调用新增符号的应用需要配套的新库。

### 首批实现进度

- [x] Windows x64 Debug、Release 构建，每个配置 4 项 CTest 通过。管道测试核对了单次 48 字节输出、后续单项修改、复位、空帧及失败回滚。
- [x] 用独立 CMake 工程编译 [用户指南](user-guide.md#combined-usb-feedback) 的 C 和 C++ 示例，分别链接静态库和 DLL。C 示例另验证空设备错误返回。C++ 示例只编译链接，不向真实设备发送反馈。
- [x] 标准 Gamepad 输入及模拟 WebHID 测试通过。Edge 验证了浏览器接入示例、原生模式未连接提示和 Arcade 重开按钮。
- [ ] 在 Emscripten 环境重新构建 Web SDK 并运行全部 Web 测试。本轮 Node 测试沿用已发布的 WASM，无法证明新源码的 WASM 构建结果。
- [ ] 按发布清单完成实体 DualSense 验收，确认组合反馈的手感和设备复位。开发分支尚未发布。

## v0.7 非阻塞震动和效果库

与 v0.6 共用开发分支。新增接口及参数见[异步震动](user-guide.md#异步震动)。本期针对 USB 兼容震动，每个设备同时播放一个效果。Windows 按需启动一个可唤醒的播放线程，Web 复用现有写入队列。效果在结束、替换、取消或关闭时失效，不会排队重放。波形触觉继续使用单独的音频接口。

维护预设时只编辑 [rumble-presets.json](../config/rumble-presets.json)，再从仓库根目录执行 `node tools/generate-rumble-presets.mjs`，连同生成的 C++ 和 JS 一起提交。新增名称时同步扩展公开枚举 `ds5_effect`，保留原有数值。`node tools/generate-rumble-presets.mjs --check` 只检查，不改文件。Windows（有 Node 时）及 Web 的 CTest 都会执行这项检查。运行时无需加载 JSON。

- [x] 实现定时脉冲、10 个一次性预设、自定义双通道关键帧、强度缩放、状态查询和停止。对照两端的关键帧，六组射击预设与 Range 的基础曲线一致。
- [x] Windows 管道验证自动停振、100 次快速替换、灯光与扳机更新、整帧接管、旧定时器、写入错误及关闭。Debug 和 Release 每个配置通过四项 CTest，Release 核心测试连续运行 15 次通过。
- [x] 通过可控时间的 Web 测试验证效果曲线、取消、断连和慢写。Edge 模拟 USB 实测失焦停止后没有重放。独立 C 和 C++ 工程用静态库及 DLL 验证新符号和空设备错误处理。
- [ ] 使用真实手柄运行 `usb_events.exe --effects` 和浏览器例程，检查手感、写入延迟、停止、拔插与波形切换。重新构建 WASM 后再评估发布。

## 后续里程碑

| 版本 | 目标 | 进入下一阶段前需要验证 |
| --- | --- | --- |
| v0.8 | 共享核心与 Linux USB | 将 Windows 句柄和异步读写移出通用设备状态。比较 hidraw 与 HIDAPI 的权限、依赖和维护成本。用同一组报告样本和真实 USB 设备验证输入、扳机、震动、灯光及拔插。 |
| v0.9 | macOS USB | 比较 IOHIDManager 与已有后端，验证授权、设备选择、断连及相同的 USB 输出。两套新后端都按能力报告支持范围，音频单独规划。 |
| v1.0 | 稳定集成 | 固化 C ABI 兼容策略、平台能力矩阵、安装包、无设备 CI 和硬件验证记录。 |
| v1.1 | 蓝牙高级输出 | 验证报告封装、校验、复位和固件差异，通过真机验证才启用对应能力。 |
| v1.2 | Python、Rust、C# 绑定 | 验证资源所有权、回调生命周期和各语言的安装示例。 |
| v1.3 | Unreal Engine 与 Unity 集成 | 分别验证编辑器、打包运行、热插拔及退出清理。 |

## 可选扩展

在效果格式稳定后评估网站效果编辑器、JSON 导入导出和示例代码生成。vcpkg、npm 等分发渠道在独立消费者测试通过后再评估。任何对外发布都另行确认。
