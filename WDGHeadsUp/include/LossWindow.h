#pragma once
// WDGWars "my losses" markers for the HUD grid.
//
// The phone owns the loss data (it reads the WDGWars my-losses map) and sends
// one message per change describing the 5x5 window around a center sector:
//
//   LOSS,<centerNorth>,<centerEast>,<25 digits>
//
// Digits run north row first, west to east (the same order as the 5x5 grid),
// one marker level per sector: 0 none, 1 grey (25+ AP lost), 2 yellow (50+),
// 3 orange (100+), 4 red (500+). The phone decides the thresholds; the HUD only
// draws the level. Pure code, no Arduino dependencies, so it runs in native tests.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace wdg {

constexpr const char* kLossQuery = "LOSS?";
constexpr const char* kLossReply = "LOSS,1";
constexpr int kLossWindowRadius = 2;
constexpr int kLossWindowSide = 2 * kLossWindowRadius + 1;  // 5
constexpr int kLossWindowCells = kLossWindowSide * kLossWindowSide;  // 25

struct LossWindow {
  int32_t centerNorth = 0;
  int32_t centerEast = 0;
  uint8_t level[kLossWindowCells] = {};
  bool valid = false;

  // Marker level for an absolute sector; 0 when outside the window or unknown.
  uint8_t levelAt(int32_t north, int32_t east) const {
    if (!valid) return 0;
    const int64_t row = static_cast<int64_t>(centerNorth) + kLossWindowRadius - north;
    const int64_t col = static_cast<int64_t>(east) - centerEast + kLossWindowRadius;
    if (row < 0 || row >= kLossWindowSide || col < 0 || col >= kLossWindowSide) return 0;
    return level[row * kLossWindowSide + col];
  }
};

// Parses a complete LOSS message; false (and out untouched) if malformed.
inline bool parseLossWindow(const char* message, LossWindow& out) {
  long north = 0, east = 0;
  int consumed = 0;
  if (sscanf(message, "LOSS,%ld,%ld,%n", &north, &east, &consumed) != 2 || consumed <= 0)
    return false;
  if (north < INT32_MIN || north > INT32_MAX || east < INT32_MIN || east > INT32_MAX)
    return false;
  const char* digits = message + consumed;
  if (strlen(digits) != static_cast<size_t>(kLossWindowCells)) return false;
  LossWindow parsed;
  for (int i = 0; i < kLossWindowCells; ++i) {
    if (digits[i] < '0' || digits[i] > '4') return false;
    parsed.level[i] = static_cast<uint8_t>(digits[i] - '0');
  }
  parsed.centerNorth = static_cast<int32_t>(north);
  parsed.centerEast = static_cast<int32_t>(east);
  parsed.valid = true;
  out = parsed;
  return true;
}

}  // namespace wdg
