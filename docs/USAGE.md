# 使用说明

适用于 AncsBridge **v1.1.2**（更早版本见 [CHANGELOG.md](../CHANGELOG.md)）。

## 1. 首次配对（iPhone）

1. 打开 Windows「设置 → 蓝牙和其他设备」，确保蓝牙已开启。
2. 在 iPhone「设置 → 蓝牙」里找到这台电脑（Windows 开机名），点击连接并配对。
3. 启动 `AncsBridge.exe`。托盘出现图标后，双击打开设置窗口。
4. 「连接」页的状态应变为 **已连接**；若显示 **等待 iPhone**，回到 iPhone 蓝牙里点一下这台电脑。
5. iPhone 上收到通知（信息、微信等）时，右下角会弹出卡片。

> iPhone 的蓝牙列表里，这台电脑可能会显示为已连接/已配对。ANCS 依赖这条配对链路；若断开了，在 iPhone 里重新点一下即可。

## 2. 主界面

### 通知弹窗
- 出现在屏幕角落（默认右下），可设 左上 / 左下 / 右上 / 右下。
- 鼠标悬停时暂停计时；离开后重新计时并自动消失。
- 关闭按钮（×）可直接关闭；点卡片其他位置也会关闭。
- 带验证码时底部有 **「点击复制 123456」** 按钮：点击 → 复制到剪贴板 → 显示「✓ 已复制」→ 约 0.7 秒后淡出。
- 开启「通知内容一键复制」后：
  - 普通通知底部显示 **「点击复制通知内容」**（只复制弹窗正文，不含标题行）。
  - 带验证码的通知并排显示 **「点击复制 123456」**（只复制验证码）和 **「复制全文」**（只复制正文，不含标题）。
  - 点击任一按钮后都会显示「✓ 已复制」并于约 0.7 秒后淡出关闭。

### 托盘菜单
- 打开设置
- 启用/停用通知弹窗
- 重新连接 iPhone
- 退出

### 设置页
**连接**
- 自动重连、重连间隔（3–60 秒）
- 数据路径显示、打开数据目录、重新加载配置

**通知**
- 弹窗开关、停留时长（1.5–30 秒）、弹窗宽度（280–640 px）、同时最多显示条数（1–8）、显示应用名称、弹出位置
- **验证码与一键复制**：
  - 自动识别验证码并显示复制按钮
  - 收到验证码时自动复制到剪贴板
  - 其他通知也显示一键复制按钮（对应 `popup.copyContent`，默认开启）
- 过滤规则：应用黑/白名单（每行一个，支持 bundle id 或名称前缀、子串匹配）、关键词过滤（关闭 / 仅显示命中 / 隐藏命中）、去重间隔（0–60 秒）

**通用**
- 主题（跟随系统 / 浅色 / 深色）
- 关闭窗口时最小化到托盘
- 开机自动启动
- 数据目录、打开日志、恢复默认设置

## 3. 配置文件

位置：`%LOCALAPPDATA%\AncsBridge\config.json`

| 键 | 默认 | 说明 |
| --- | --- | --- |
| `connection.autoReconnect` | `true` | 断线自动重连 |
| `connection.reconnectDelaySec` | `5` | 重连间隔秒数，范围 3–60 |
| `popup.enabled` | `true` | 是否弹窗 |
| `popup.durationMs` | `6000` | 停留毫秒数，1500–30000 |
| `popup.width` | `380` | 弹窗宽度，280–640 |
| `popup.maxVisible` | `4` | 同时最多显示的弹窗数量，1–8 |
| `popup.position` | `bottom-right` | `bottom-right` / `bottom-left` / `top-right` / `top-left` |
| `popup.showAppName` | `true` | 是否在卡片顶部显示应用名 |
| `popup.copyContent` | `true` | 所有通知弹窗显示一键复制按钮，复制正文（不含标题；带验证码时额外提供「复制全文」；关闭后仅保留验证码复制） |
| `otp.enabled` | `true` | 是否识别验证码并显示复制按钮 |
| `otp.autoCopy` | `true` | 收到验证码通知时自动复制到剪贴板 |
| `filter.appMode` | `off` | `off` / `blacklist` / `whitelist` |
| `filter.apps` | `[]` | 应用过滤列表 |
| `filter.keywordMode` | `off` | `off` / `include` / `exclude` |
| `filter.keywords` | `[]` | 关键词列表 |
| `filter.dedupSec` | `3` | 去重窗口（秒），0–60 |
| `general.theme` | `system` | `system` / `light` / `dark` |
| `general.closeToTray` | `true` | 关窗最小化到托盘 |
| `general.autoStart` | `false` | 开机自启 |

手动编辑 JSON 后，点击设置 → 连接 → 「重新加载配置」即可生效。

## 4. 验证码识别说明

采用保守打分规则（移植自 SmsPop）：

- 只把 **4–8 位连续数字**视为候选；11 位手机号整段跳过，不会切出中间的 6 位。
- 1900–2099 的 4 位数（年份）直接排除。
- 关键词（验证码、校验码、动态码、安全码、确认码、短信密码、verification code、one-time code、security code、otp）附近加分。
- 分数达不到阈值就**不识别**（宁可漏掉，也不给错）。
- 识别范围是弹窗显示的文字（标题 + 副标题 + 正文）。

## 5. 日志与排障

- 日志：`%LOCALAPPDATA%\AncsBridge\ancsbridge.log`，设置 → 通用 → 「打开日志文件」。
- 常见日志关键字：`[BLE]`、`[ANCS]`、`[OTP]`、`[UI]`、`[TRAY]`、`[CRASH]`。
- 连接不上时先看日志里的 `订阅结果：NotificationSource=… DataSource=…`（0 为成功）。
- 若程序异常会弹窗提示并把异常信息写入日志（`[CRASH]` 行）。

### 蓝牙鼠标/键盘卡顿
项目已做了 Radio 占用优化：订阅成功后停止所有 BLE 广播，降低重连扫描/健康检查频率。若仍然卡顿，可参考 [BLUETOOTH.md](BLUETOOTH.md) 的系统侧建议（Wi-Fi 5GHz、蓝牙节电、关闭「蓝牙设备发现」）。

## 6. 开机自启

设置 → 通用 → 「开机自动启动」使用**任务计划程序**在当前用户下注册一个名为 `AncsBridge` 的登录任务：

- **触发方式**：当前用户登录时立即启动，不经过资源管理器 Run 启动项的延迟与限流，开机后能更早连上 iPhone。
- **优先级**：任务优先级设为 Normal（4，任务计划程序默认是 7/Below normal）；应用以 `--autostart` 参数启动时还会把进程优先级提升为 `ABOVE_NORMAL_PRIORITY_CLASS`（日志中会记录「开机自启启动：进程优先级已提升为 ABOVE_NORMAL」）。
- **旧版迁移**：开启时会删除旧的 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\AncsBridge`，避免重复启动；新版本首次启动时如果配置里 `general.autoStart=true` 会自动完成迁移。
- **回退**：如果任务计划程序注册失败（例如受限账户/策略限制），自动回退写入注册表 `HKCU\...\Run\AncsBridge`，功能不受影响。
- **关闭**：取消勾选会同时删除计划任务与注册表 Run 值。

可在 PowerShell 中查看：`Get-ScheduledTask -TaskName AncsBridge | Format-List`；或 `schtasks /Query /TN AncsBridge`。

> 开机自启可能比资源管理器早启动 1–2 秒，此时托盘图标会暂时注册失败。v1.1.1 起程序会监听 `TaskbarCreated` 并自动重试（最长 60 秒），无需手动干预；若 60 秒后仍无图标，查看日志中的 `[TRAY]` 行。
