# 更新日志

版本号定义在 `src/version.h`；每次发版同步更新本文件、README、docs/USAGE.md 与 GitHub Release。

## v1.1.4 — 2026-12-30

### 修复

- **iPhone 离开后重连失败时进程崩溃**：2026-12-30 10:58:59 日志中 `第 2 次取 ANCS 服务失败：状态 GattCommunicationStatus(1)` 后 3 ms 触发 `0xC0000005`，经符号化定位到 `write_cccd()`（`src/link.cpp:278`）被 `run_round()` 收尾逻辑以空 `IGattCharacteristic` 指针调用。
  - 断链后新一轮 `run_round()` 在 `get_ancs_service()` 即失败并跳出，`dsChar` / `nsChar` 仍为空；旧收尾逻辑无条件执行 `write_cccd(dsChar, CCCD_NONE, 2000)`，在 `ch->WriteClientCharacteristicConfigurationDescriptorAsync()` 处解引用空指针崩溃。
  - `write_cccd()` 增加空指针保护；收尾时仅在链路仍健康的情况下访问 iPhone 的 WinRT COM 对象（`RemoveValueChanged` / 关闭 CCCD / 取消 `IGattSession` 保活），链路已断时只排空在途回调并释放委托，避免访问已失效的蓝牙栈代理（同时也是旧版 `Windows.Devices.Bluetooth.dll +0x57312` 崩溃的诱因）。

### 验证

- 新增 `tests/test_link_teardown.cpp`：覆盖空 `IGattCharacteristic` 调用 `write_cccd()` 不崩溃、停止标志优先级；全量单元测试通过。

## v1.1.3 — 2026-12-30

### 修复

- **断链重连时点击界面导致卡住或崩溃**：
  - 此前设置/托盘中的「重新连接」「重新加载配置」「恢复默认设置」「退出」会由 UI 线程同步 `join()` 蓝牙链路线程，而断链时后台 `get_ancs_service()` 会连续 8 次重试（每次 8 秒异步等待 + 5 秒休眠，且完全不检查停止标志），最长约 104 秒不返回，期间整个窗口无响应。
  - 链路线程改为请求式停止/重启：UI 只投递 `request_stop()` / `request_restart()`，由后台自行完成收尾并进入下一轮；仅进程退出时才做有限等待。
  - `await_op()` 增加停止信号，所有 WinRT 异步等待（设备枚举、ANCS 服务获取、CCCD 订阅、GATT 广播）均可在 50 ms 内取消；断链（`connected=0`）时 ANCS 服务重试由 8 次降为 2 次，避免无意义的 100 秒空转。
  - 区分「链路重启」与「进程退出」的清理：重启时完整反注册 `ValueChanged`、关闭 CCCD、取消 `IGattSession` 保活，并等待在途 WinRT 回调排空后再释放委托对象，避免 Windows 蓝牙栈回调已释放的 `DelegateBase`（`Windows.Devices.Bluetooth.dll` 内 `0xC0000005`）。

### 验证

- 新增 `tests/test_link_cancel.cpp`：验证 `await_op()` 在停止信号下返回取消 HRESULT、调用 `IAsyncInfo::Cancel()` 且响应在 1 秒内完成，同时覆盖原有超时路径；全量单元测试通过。

## v1.1.2 — 2026-12-24

### 修复

- **一键复制不再包含标题**：弹窗「点击复制通知内容」/「复制全文」此前会把通知标题与正文拼接后一起写入剪贴板（如 `张三\n晚上一起吃饭吗…`）。现在只复制弹窗正文区（`subtitle + message`），不再包含标题行；仅当通知没有正文（只有标题）时才回退复制标题。
  - 提取逻辑独立为 `build_popup_copy_text()`（`src/popup.cpp`），并补充对应单元测试。

## v1.1.1 — 2026-12-24

### 新增

- **应用程序图标**：新增 `assets/AncsBridge.ico`（16/24/32/48/64/128/256 多尺寸，与托盘图标同一设计），由 `src/AncsBridge.rc.in` 在构建时嵌入 EXE；资源管理器、任务栏、Alt+Tab 不再显示默认空白图标。同时写入 `VS_VERSION_INFO`（文件版本、产品名、描述），版本号自动取自 `src/version.h`。图标可用 `assets/make_icon.py` 重新生成。

### 修复

- **开机自启后托盘图标消失**：任务计划程序登录任务可能比 `explorer.exe` 早 1–2 秒启动，此时 `Shell_NotifyIconW(NIM_ADD)` 会失败，旧版既不记录也不重试，导致托盘图标永久缺失、无法打开设置。
  - 监听 `TaskbarCreated` 消息（资源管理器创建/重建任务栏时广播），立即重建托盘图标；
  - 启动后若注册失败，每 2 秒重试一次，最长 60 秒，成功或超时后停止计时器；
  - 托盘注册成功/失败/恢复均写 `[TRAY]` 日志，便于排障；
  - 托盘右键菜单增加 `WM_NULL` 收尾，避免 Windows 11 下菜单点击后不消失。

### 验证

- 新增 `tests/test_tray.cpp`：覆盖首次注册、重复重建、`TaskbarCreated` 广播后重建、移除状态；全部单元测试通过。

## v1.1.0 — 2026-12-23

### 新增

- **通知内容一键复制开关**：新增配置项 `popup.copyContent`（默认 `true`）及设置 → 通知 →「验证码与一键复制」中的开关「其他通知也显示一键复制按钮」。
  - 普通通知：弹窗底部显示「点击复制通知内容」，复制通知的标题与正文。
  - 带验证码的通知：并排显示「点击复制 验证码」与「复制全文」两个按钮。
  - 关闭开关：仅保留原有的验证码识别与复制按钮。
  - 点击后显示「✓ 已复制」，约 0.7 秒后淡出关闭。
- 设置界面通知页新增该开关，卡片调整为「验证码与一键复制」。

### 优化

- **开机自启优先级提升**：
  - 由注册表 `HKCU\...\Run` 升级为任务计划程序登录任务（任务名 `AncsBridge`），登录即启动、无延迟，不受资源管理器启动项延迟/限流影响。
  - 任务优先级设为 Normal（4，高于默认的 7），并以 `--autostart` 参数启动；应用检测到该参数后把进程优先级提升为 `ABOVE_NORMAL_PRIORITY_CLASS`，BLE 链路更早就绪。
  - 自动迁移旧版 Run 项（避免重复启动）；任务计划程序不可用时自动回退到 Run 注册表项。
  - 设置 → 通用页增加说明文字。

### 版本与文档

- 版本号更新为 `v1.1.0`：设置窗口「数据与关于」、启动日志、README、docs/USAGE.md。
- 新增单元测试：配置读写与默认值（`tests/test_config.cpp`）、开机自启任务注册/查询/删除（`tests/test_autostart.cpp`）、弹窗一键复制交互（`tests/test_popup_copy.cpp`）。

## v1.0.0 — 2026-12-16

- 首个发布版本：Win32 + WinRT 原生实现，BLE ANCS 通知桥接、自绘通知弹窗、验证码识别/自动复制、应用与关键词过滤、去重、深色模式、托盘与设置界面。
- 修复 Windows.Devices.Bluetooth 委托 ABI 导致的收通知崩溃、弹窗生命周期重影问题。
- 订阅 ANCS 后释放 GATT 服务端并降低轮询/扫描频率，减少对蓝牙鼠标的干扰。
