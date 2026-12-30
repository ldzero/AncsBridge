# 蓝牙使用与架构说明

## 1. 连接模型

```
iPhone (BLE central)  ⇄  Windows PC (BLE peripheral)
        └── ANCS 服务（iOS 提供）由 PC 侧作为 GATT 客户端订阅
```

- 程序在 `run_round()` 中依次启动：
  1. **GATT 服务端**（`GattServiceProvider`，presence 服务 `0xFFF0` / 特征 `0xFFF1`，可连接 + 可发现）—— 让 iPhone 能发现并连接 PC。
  2. **ANCS 服务请求广播**（`BluetoothLEAdvertisementPublisher`，0x15 128-bit service solicitation，ANCS UUID）—— 告诉 iPhone「我要 ANCS」。
- iPhone 连上后通过 `GattDeviceService(ANCS)` 拿到三个特征：
  - Notification Source（NS）：iPhone 推送通知事件（uid、category、flags）
  - Control Point（CP）：PC 写入请求（`Get Notification Attributes`）
  - Data Source（DS）：iPhone 返回属性数据（app id / title / subtitle / message）
- 通知流：NS 事件 → 排队 → CP 写请求（带响应）→ DS 数据分片 → `parse_ds_response` 拼出完整文本 → 回调上层弹窗/验证码。
- `IGattSession.SetMaintainConnection(true)` 保持连接；健康检查每 3 秒看 `ConnectionStatus` 与 `SessionStatus`，连续 5 次失败才判定断开。

## 2. 广播与射频占用（已优化）

| 项目 | 现状 |
| --- | --- |
| 订阅成功后 | **立即 `adv.stop()` + `gatt.stop_advertising()`**：此时 iPhone 已连接，广播无用，停掉可避免与 BLE 鼠标/键盘等共享控制器时隙 |
| 重连发现轮询 | 5 秒一次 `FindAllAsyncAqsFilter` |
| 连接等待轮询 | 300 ms 一次 `ConnectionStatus` |
| 健康检查 | 3 秒一次 |
| 空闲订阅刷新 | 静默 300 秒才重写 2 次 CCCD |
| 重连延迟 | 默认 5 秒（可设 3–60 秒） |
| 取 ANCS 服务失败重试 | 链路已连接时 5 秒一次、最多 8 次；链路已断连（`connected=0`）时仅 2 次即快速失败 |
| 停止/重启响应 | 所有 WinRT 异步等待可被停止信号在 50 ms 内取消；UI 线程不 `join()` 链路线程 |

断开/失败后下一轮 `run_round()` 会重新拉起两个广播；因此不影响重连。

### 仍然存在的固有开销

- 与 iPhone 的 **BLE 连接本身**（connection event）。Windows 不暴露 connection interval，无法通过 WinRT 调低。
- Windows 系统级蓝牙扫描（如「蓝牙设备发现」开启时）与 Wi-Fi 2.4 GHz 共存，都会与 BLE 鼠标争抢射频。

## 3. 卡顿排查建议（系统侧）

1. **Wi-Fi 尽量用 5 GHz**：很多机型（如 Intel 无线网卡）Wi-Fi 与蓝牙共享 2.4 GHz 射频/天线，2.4 GHz Wi-Fi 会明显加剧 BLE HID 延迟。
2. **关闭蓝牙适配器节电**：设备管理器 → 蓝牙 → 适配器 → 属性 → 电源管理 → 取消「允许计算机关闭此设备以节约电源」。
3. **关闭「蓝牙设备发现」**：设置 → 蓝牙和其他设备 → 关掉持续扫描选项。
4. 减少同时连接的经典蓝牙音频设备数量。
5. 用 BLE 抓包或蓝牙日志确认订阅后广播已停（本程序日志中订阅成功后会执行停广播，无额外日志行）。

## 4. 关键源码索引

| 文件 | 作用 |
| --- | --- |
| `src/link.cpp` | BLE 会话、广播、订阅、健康检查、重连 |
| `src/ancs.cpp` | ANCS NS/DS 协议解析与请求构造 |
| `src/otp.cpp` | 验证码提取（保守打分） |
| `src/popup.cpp` | 自绘通知弹窗（进场/淡出/复制按钮） |
| `src/app_main.cpp` | 入口、单实例、托盘、消息分发、剪贴板 |
| `src/settings_window.cpp` | 设置界面（连接/通知/通用） |
| `src/filter.cpp` | 过滤与去重 |
| `src/winrt_base.h` | 手写 WinRT ABI（IUnknown/IInspectable、委托、IBuffer、async） |
| `src/winrt_gen.h` | 手写 WinRT 接口声明（GATT 等） |
