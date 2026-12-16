// Best-effort one-time-code (OTP) extraction from notification text.
// Ported from sms-pop-rs `smspop-core::otp` — deliberately conservative scoring:
// prefers "no code" over "wrong code".
#pragma once
#include <string>

// Returns the most plausible verification code in `text`, or "" if none passes the threshold.
std::string extract_otp(const std::string& text);
