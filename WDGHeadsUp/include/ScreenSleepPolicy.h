#pragma once
// Screen-sleep timer: turn the AMOLED panel off after a quiet period while no
// phone is connected over BLE. Pure logic (no graphics/BLE) so the native
// test environment can cover it. Uses unsigned millis() math (wrap-safe).
#include <stdint.h>

namespace wdg {

class ScreenSleepPolicy {
 public:
  // Quiet time before the panel turns off while disconnected.
  static constexpr uint32_t kTimeoutMs = 60000;

  enum class Action : uint8_t { None, Sleep, Wake };

  explicit ScreenSleepPolicy(uint32_t nowMs = 0) : lastActivityMs_(nowMs) {}

  // Call every loop. `connected` = a phone holds an authenticated BLE link
  // (driving session or open app, including pairing). `activity` = touch,
  // BOOT button or another deliberate user input since the last call.
  Action update(uint32_t nowMs, bool connected, bool activity) {
    if (connected || activity) {
      // A live link counts as continuous activity, so the timer starts
      // counting only from the moment the phone disconnects.
      lastActivityMs_ = nowMs;
      if (asleep_) { asleep_ = false; return Action::Wake; }
      return Action::None;
    }
    if (!asleep_ && static_cast<uint32_t>(nowMs - lastActivityMs_) >= kTimeoutMs) {
      asleep_ = true;
      return Action::Sleep;
    }
    return Action::None;
  }

  bool asleep() const { return asleep_; }

 private:
  uint32_t lastActivityMs_;
  bool asleep_ = false;
};

}  // namespace wdg
