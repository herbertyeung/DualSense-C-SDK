# DualSense USB 与 XInput 回归测试

在 Windows 10/11 的 Visual Studio 开发者终端中，从仓库根目录运行。测试用例使用合成日志，无需手柄。

```powershell
cmake -S . -B build -A x64 -DDS5_BUILD_TESTS=ON -DDS5_BUILD_TOOLS=ON
cmake --build build --config Release --target dualsense_regression regression_tests
ctest --test-dir build -C Release -R regression_tests --output-on-failure
$cli = ".\build\Release\dualsense_regression.exe"
& $cli record first.jsonl 30 auto baseline.json
& $cli record second.jsonl 30 auto
& $cli analyze second.jsonl 30
& $cli diff baseline.json second.jsonl 10
```

- `record LOG [SECONDS [auto|SLOT [BASELINE]]]` 默认录制 30 秒，跟踪 SDK 首个可打开的 USB DualSense。默认 auto 每 100 毫秒扫描 0–3 号 XInput 槽位，找到唯一可见设备后锁定该槽位直至录制结束。发现多个设备时请指定 0–3 中的一个编号重试。输出文件会被覆盖。录制期间可拔插同一手柄。控制台显示两层连接状态。所选槽位离线时，工具每秒探测其他槽位，首次发现可见设备时提示槽位号，日志始终只记录指定槽位。
- `baseline LOG BASELINE` 将已有日志保存为 JSON 数组。分析与比较都接受工具生成的 JSONL 或 JSON 数组。
- `analyze LOG [WINDOW_MS]` 默认用 30 毫秒匹配两层按下沿，支持任一层先到。每个按下沿只匹配一次。报告给出事件时间，配对时另列 XInput 减 HID 的微秒差。
- `diff BASELINE LOG [TOLERANCE_MS]` 按来源、控件、值分组，按时间顺序配对。重复项数量不同时优先跳过距离更远的多余项。报告列出新增（added）、丢失（missing）和相对录制起点偏移超过容差（默认 10 毫秒）的事件（timing）。手动复测应尽量保持相同节奏，模拟量的原始抖动也会产生差异。

退出码 0 表示成功且无发现，1 表示检测到异常候选或差异，2 表示参数、采集或文件错误。analyze 返回 3 表示缺少一层数据，此时只执行单层重复检测，即使发现重复也返回 3。

## 日志与检测规则

```jsonl
{"us":100000,"source":"hid","control":"a","value":1}
{"us":105000,"source":"xinput","control":"a","value":1}
```

两路共用单调时钟，us 表示从启动采集到程序观察到状态的微秒数。SDK USB 会话负责枚举、overlapped 读取和报告解码。每次等待 HID 最多 1 毫秒，枚举和系统调度可能延长轮询间隔。短于采样间隔的按键可能丢失。

connected 和按键用 1/0 表示连接或按下、断开或松开。初始按住视作按下。叉、圈、方、三角依次映射为 a、b、x、y，方向键按四个方向拆分。lt/rt 为 0–255，lx/ly/rx/ry 保留原值（HID 0–255，XInput 有符号 16 位）。首帧记录全部轴，此后只记录变化。

- xinput_unobserved 表示整份日志缺少 XInput 事件。hid_unobserved 表示缺少 HID 事件。两种情况下均标记 cross_layer=inconclusive，跳过双发、缺失和重连失效判定。
- double_fire_candidate 表示两层同键按下落入时间窗。正常映射也能产生这种配对。
- missing_xinput 表示可映射的 HID 按下缺少对应按下。PS、静音、触摸板和扳机数字位只在 HID 层统计。
- repeat 表示未松开又按下、窗口内快速重按，或物理键持续按住期间虚拟键再次触发。快速手动连按也可能命中。
- reconnect_failed 要求断开前已观察到有效 XInput 活动。HID 断开重连后出现可映射按下或明显模拟输入，但从首次活动前一个匹配窗口到下次断开或日志结束都没有 XInput 活动时，报告重连失效候选。扳机须大于 30，摇杆须偏离中心超过 32（HID）或 8192（XInput）。

## Steam Input 游戏复测

只连接一只手柄，选用标准游戏手柄布局。启动游戏并启用 Steam Input，开始录制后切回游戏，在可按一次只移动一项的菜单中间隔一秒短按方向键，记录每次移动的项数。再关闭该游戏的 Steam Input，重启游戏并重复录制作为对照。核对两次分析结果、对应按键和游戏中实际移动次数。

工具在独立进程中轮询，不注入游戏。部分 Steam Input 配置只让游戏进程看到虚拟设备。如果控制台未显示 XInput 连接，先核对槽位和虚拟设备可见性。仅凭外部日志无法确认游戏消费了两路输入。
