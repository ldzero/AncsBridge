// Windows autostart management.
//
// Preferred: a Task Scheduler "At log on" task for the current user. Task Scheduler starts
// logon tasks without the Explorer Run-key throttling/delay and gives the process a normal
// (not below-normal) priority, so AncsBridge comes up earlier after sign-in.
// Fallback: the classic HKCU\...\Run value when the task cannot be registered.
#pragma once
#include <string>

// True when the scheduled task OR the legacy Run value exists.
bool autostart_is_enabled(const std::wstring& taskName = L"AncsBridge");

// Register the logon task (removing any legacy Run value on success); falls back to the
// HKCU Run value if Task Scheduler registration fails. Returns true if either succeeded.
bool autostart_enable(const std::wstring& exePath, const std::wstring& args = L"--autostart",
                      const std::wstring& taskName = L"AncsBridge");

// Remove both the scheduled task and the legacy Run value.
void autostart_disable(const std::wstring& taskName = L"AncsBridge");
