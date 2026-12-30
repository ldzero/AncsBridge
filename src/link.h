#pragma once
#include "util.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>

struct PhoneNotification {
    uint32_t uid = 0;
    std::string app, title, subtitle, message;
    std::string deviceId;
};

enum class LinkState { Starting, Advertising, WaitingForDevice, Connecting, Subscribing, Subscribed, Reconnecting, Error, Stopped };
const wchar_t* link_state_name(LinkState state);

// Owns the BLE/ANCS supervisor thread. Only one instance may be active per adapter.
class AncsLink {
public:
    using StateCb = std::function<void(LinkState, const std::string&)>;
    using NotifCb = std::function<void(const PhoneNotification&)>;

    AncsLink() = default;
    ~AncsLink();
    AncsLink(const AncsLink&) = delete;
    AncsLink& operator=(const AncsLink&) = delete;

    void start(StateCb onState, NotifCb onNotif);
    // Non-blocking requests: safe to call from the UI thread while the link is mid-handshake.
    void request_stop();
    void request_restart();
    // Blocking shutdown for process exit only; waits briefly for the supervisor thread to unwind.
    void shutdown();
    void set_options(int reconnectDelayMs, bool autoReconnect);
    bool running() const { return running_.load(); }

private:
    void run();
    void emit(LinkState s, const std::string& detail = "");

    std::thread thread_;
    std::atomic<bool> stop_{false};     // process is shutting down (skip COM teardown)
    std::atomic<bool> abort_{false};    // abort the current connection round promptly
    std::atomic<bool> restart_{false};  // user requested a full reconnect after teardown
    std::atomic<bool> running_{false};
    std::atomic<int> reconnectDelayMs_{2000};
    std::atomic<bool> autoReconnect_{true};
    StateCb onState_;
    NotifCb onNotif_;
};
