# 使用说明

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
- **验证码识别与复制**：显示复制按钮、收到验证码自动复制到剪贴板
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
- 常见日志关键字：`[BLE]`、`[ANCS]`、`[OTP]`、`[UI]`、`[CRASH]`。
- 连接不上时先看日志里的 `订阅结果：NotificationSource=… DataSource=…`（0 为成功）。
- 若程序异常会弹窗提示并把异常信息写入日志（`[CRASH]` 行）。

### 蓝牙鼠标/键盘卡顿
项目已做了 Radio 占用优化：订阅成功后停止所有 BLE 广播，降低重连扫描/健康检查频率。若仍然卡顿，可参考 [BLUETOOTH.md](BLUETOOTH.md) 的系统侧建议（Wi-Fi 5GHz、蓝牙节电、关闭「蓝牙设备发现」）。

## 6. 开机自启

设置 → 通用 → 「开机自动启动」会写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\AncsBridge`，值为当前 exe 路径；取消勾选即删除。
