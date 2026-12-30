# AncsBridge

把 iPhone 的通知桥接到 Windows 桌面 —— 一个原生 Win32 + WinRT 的小工具，不需要安装 App Store 客户端，也不需要重装系统组件。

当前版本：**v1.1.4**（更新内容见 [CHANGELOG.md](CHANGELOG.md)）

- **原理**：Windows 电脑作为 BLE 外设（peripheral）启动 ANCS（Apple Notification Center Service）客户端会话；iPhone 作为 central 连接过来，通过 GATT 把通知推送到电脑。
- **特性**：右下角原生自绘弹窗、验证码自动识别并复制到剪贴板、通知内容一键复制、应用/关键词过滤、去重、可配置外观、任务计划程序开机自启。

## 功能

| 功能 | 说明 |
| --- | --- |
| BLE ANCS 接收 | 通过 Windows 自带蓝牙（WinRT GATT API）直接读取 iPhone 通知 |
| 通知弹窗 | 右下角堆叠卡片，可配置宽度、停留时长、最大条数、位置 |
| 验证码识别 | 从通知文本中保守提取 4–8 位验证码；弹窗显示「点击复制」按钮 |
| 验证码自动复制 | 收到带验证码的通知时自动写入剪贴板（可关） |
| 通知内容一键复制 | 每条通知弹窗都有复制按钮，只复制正文内容（不含标题）；带验证码时并排显示「复制验证码 / 复制全文」（可关） |
| 通知过滤 | 按 App 黑名单/白名单、关键词、去重间隔过滤 |
| 设置界面 | 连接 / 通知 / 通用三页；配置写入 JSON，修改即时生效 |
| 托盘 | 关闭到托盘、开机自启、托盘菜单切换弹窗/重连 |
| 开机自启 | 任务计划程序登录任务：登录即启动（不经过资源管理器启动项延迟），进程优先级高于普通启动项；不可用时回退注册表 Run |
| 深色模式 | 跟随系统 / 浅色 / 深色 |

## 系统要求

- **Windows 10 1809+ / Windows 11**，蓝牙适配器支持 BLE（Bluetooth 4.0+）。
- 本机为 **Win11 24H2** 实测；Win10 较新版本应可用（使用 `Windows.Devices.Bluetooth.*` WinRT API）。
- iPhone 已在系统蓝牙中与这台电脑配对过（ANCS 需要配对/信任关系）。
- 发布版为单文件 `AncsBridge.exe`（~350 KB），无需运行库。

## 快速开始

1. **配对 iPhone**：在 iPhone「设置 → 蓝牙」中让这台电脑出现在列表并配对（连接一次）。
2. **运行** `build/AncsBridge.exe`，托盘出现图标；双击或菜单「打开设置」。
3. 设置 → 「连接」页应显示「已连接」；若显示「等待 iPhone」，在 iPhone 蓝牙里点一下这台电脑重新连接。
4. iPhone 收到通知（短信/微信/邮件…）时，右下角弹出卡片；含验证码时按钮可点击复制。

> 首次连接时 Windows 可能提示权限，请允许蓝牙访问。

## 构建

需要 **MinGW-w64 g++（15+）**，在 MSYS2/Git Bash 环境下：

```bash
./build.sh release     # build/AncsBridge.exe（-O2 -s）
./build.sh debug       # 带调试符号
```

等价的手工命令见 `build.sh`（源文件 + 链接库一览）。

单元测试：

```bash
tests/run_tests.sh
```

## 配置

配置文件：`%LOCALAPPDATA%\AncsBridge\config.json`，日志：`%LOCALAPPDATA%\AncsBridge\ancsbridge.log`。

```jsonc
{
  "connection": { "autoReconnect": true, "reconnectDelaySec": 5 },
  "popup": { "enabled": true, "durationMs": 6000, "width": 380, "maxVisible": 4,
             "position": "bottom-right", "showAppName": true, "copyContent": true },
  "otp": { "enabled": true, "autoCopy": true },
  "filter": { "appMode": "off", "apps": [], "keywordMode": "off", "keywords": [], "dedupSec": 3 },
  "general": { "theme": "system", "closeToTray": true, "autoStart": false }
}
```

界面里的修改会立即保存；手动改文件后点设置页的「重新加载配置」生效。详见 [docs/USAGE.md](docs/USAGE.md)。

## 目录结构

```
src/            应用源码（Win32 GUI + WinRT 手写 ABI）
  link.cpp      BLE/ANCS 会话、广播、重连、健康检查
  ancs.cpp      ANCS 协议解析
  otp.cpp       验证码提取（保守打分）
  autostart.cpp 开机自启（任务计划程序登录任务 + Run 回退）
  popup.cpp     自绘通知弹窗
  settings_window.cpp  设置界面
  version.h     版本号
  AncsBridge.rc.in  图标与版本资源模板
assets/         应用图标 AncsBridge.ico 与生成脚本 make_icon.py
tests/          单元测试与测试 harness
docs/           使用说明、架构与蓝牙说明
build.sh        一键构建脚本
```

## 蓝牙与性能说明

- ANCS 会话期间：订阅成功后**立即停止所有 BLE 广播**，不再占用 2.4 GHz 时隙；断开后下一轮重新广播。
- 重连扫描、健康检查、空闲刷新都做了降频，尽量减少对 BLE 鼠标/键盘等设备的影响。
- 仍会保留与 iPhone 的一条 BLE 连接（ANCS 必需）。更多分析见 [docs/BLUETOOTH.md](docs/BLUETOOTH.md)。

## 已知限制

- Windows 不暴露 BLE 连接间隔，无法进一步降低 BLE 连接本身的开销。
- 仅支持 Windows（依赖 WinRT 蓝牙 API 与 Win32 UI）。
- 通知文本为纯文本展示，不解析扩展属性（如通知的完整附件）。
- 需要 iPhone 端在蓝牙里保持与本机的配对/连接。

## 更新日志

### v1.1.4

- **修复 iPhone 离开后重连失败时崩溃**：断链后新一轮连接在取 ANCS 服务失败、尚未拿到特征对象时，收尾逻辑不再对空指针调用 CCCD 写入；链路已断时跳过对失效 WinRT COM 代理的清理，只排空在途回调并释放委托，进程不再退出。

### v1.1.3

- **修复断链重连时点击界面卡住/崩溃**：设置与托盘的「重新连接」「重新加载配置」「恢复默认设置」「退出」不再阻塞 UI 线程等待蓝牙链路退出；后台所有 WinRT 异步等待均可即时取消，并重连时完整反注册事件回调、排空在途回调后再释放委托对象。断链状态下 ANCS 服务重试由 8 次降为 2 次，更快重新广播等待 iPhone。

### v1.1.2

- **修复一键复制带上标题**：弹窗「点击复制通知内容」/「复制全文」只复制正文（`subtitle + message`），不含标题行；仅当通知没有正文（只有标题）时才回退复制标题。

### v1.1.1

- **应用图标**：嵌入多尺寸 `AncsBridge.ico`（与托盘图标同一设计）及文件版本信息，EXE 在资源管理器/任务栏中显示自身图标。
- **修复开机自启后托盘图标消失**：登录任务早于资源管理器启动时，`NIM_ADD` 失败不再被静默忽略；改为监听 `TaskbarCreated` 并定时重试（最长 60 秒），图标会自动恢复，并设置 `[TRAY]` 日志。

### v1.1.0

- **开机自启升级**：改用任务计划程序创建当前用户的登录任务（`AncsBridge`），登录即启动，不再受资源管理器 Run 启动项延迟/限流影响；任务优先级设为 Normal（高于默认任务），以 `--autostart` 启动时进程提升为 `ABOVE_NORMAL_PRIORITY_CLASS`；注册失败自动回退到原来的 `HKCU\...\Run` 注册表项。
- **通知内容一键复制**：新增开关「其他通知也显示一键复制按钮」（配置文件 `popup.copyContent`，默认开启）。普通通知底部显示「点击复制通知内容」；带验证码的通知并排显示「复制验证码 xxx」与「复制全文」。关闭后仅保留验证码复制按钮。
- 版本号更新为 `v1.1.0`（设置 → 通用 → 数据与关于、启动日志）。
- 新增单元测试：配置读写、开机自启任务注册、弹窗复制按钮交互。

完整记录见 [CHANGELOG.md](CHANGELOG.md)。

## 许可

MIT License（见 `LICENSE`）。
