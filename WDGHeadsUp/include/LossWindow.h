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
#include <limits.h>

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

constexpr int kLossNameMax = 24;

struct LossDetail {
  int32_t north = 0;
  int32_t east = 0;
  bool lost = false;          // false: skirmish
  int32_t apsLost = 0;
  int32_t flips = 0;
  int32_t ownerAps = 0;
  int32_t attackerColor = -1; // RGB565, -1 none
  int32_t ageSeconds = -1;    // at arrival, -1 unknown
  char owner[kLossNameMax + 1] = {};
  char attacker[kLossNameMax + 1] = {};
  bool valid = false;
};

namespace loss_detail {
// Next comma-separated field into out (at most cap-1 chars); false if too long.
inline bool field(const char*& p, char* out, size_t cap, bool last) {
  size_t n = 0;
  while (*p && *p != ',') {
    if (n + 1 >= cap) return false;
    out[n++] = *p++;
  }
  out[n] = '\0';
  if (last) return *p == '\0';
  if (*p != ',') return false;
  ++p;
  return true;
}
inline bool number(const char* s, bool allowNone, int32_t& out) {
  if (allowNone && strcmp(s, "-") == 0) { out = -1; return true; }
  if (!*s) return false;
  long long v = 0;
  for (const char* c = s; *c; ++c) {
    if (*c < '0' || *c > '9') return false;
    v = v * 10 + (*c - '0');
    if (v > INT32_MAX) return false;
  }
  out = static_cast<int32_t>(v);
  return true;
}
inline bool coordinate(const char* s, int32_t& out) {
  const bool negative = s[0] == '-';
  int32_t v = 0;
  if (!number(negative ? s + 1 : s, false, v)) return false;
  out = negative ? -v : v;
  return true;
}
inline bool name(const char* s) {
  for (const char* c = s; *c; ++c)
    if (static_cast<unsigned char>(*c) < 32 || static_cast<unsigned char>(*c) > 126) return false;
  return true;
}
}  // namespace loss_detail

// Parses a complete LOSSD message; false (and out untouched) if malformed.
inline bool parseLossDetail(const char* message, LossDetail& out) {
  if (strncmp(message, "LOSSD,", 6) != 0) return false;
  const char* p = message + 6;
  char f[8][16];
  for (int i = 0; i < 8; ++i)
    if (!loss_detail::field(p, f[i], sizeof(f[i]), false)) return false;
  LossDetail d;
  if (!loss_detail::field(p, d.owner, sizeof(d.owner), false) ||
      !loss_detail::field(p, d.attacker, sizeof(d.attacker), true))
    return false;
  if (!loss_detail::coordinate(f[0], d.north) || !loss_detail::coordinate(f[1], d.east))
    return false;
  if (strcmp(f[2], "L") == 0) d.lost = true;
  else if (strcmp(f[2], "S") != 0) return false;
  if (!loss_detail::number(f[3], false, d.apsLost) ||
      !loss_detail::number(f[4], false, d.flips) ||
      !loss_detail::number(f[5], false, d.ownerAps) ||
      !loss_detail::number(f[6], true, d.attackerColor) ||
      !loss_detail::number(f[7], true, d.ageSeconds))
    return false;
  if (d.attackerColor > 0xFFFF || !d.owner[0] || !loss_detail::name(d.owner) ||
      !loss_detail::name(d.attacker))
    return false;
  d.valid = true;
  out = d;
  return true;
}

// One detail per sector of the current window.
//
// H8.55: eventWall is the local wall-clock second the loss happened, when
// known (0 otherwise). Details restored from the microSD card after a reboot
// carry no live age (ageSeconds -1); their age comes back from eventWall once
// the HUD knows the time again.
struct LossDetailTable {
  LossDetail entry[kLossWindowCells];
  uint32_t receivedMs[kLossWindowCells] = {};
  int64_t eventWall[kLossWindowCells] = {};

  void clear() {
    for (auto& e : entry) e.valid = false;
    for (auto& w : eventWall) w = 0;
  }
  // Replaces the sector's detail, or takes a free slot; false when full.
  bool put(const LossDetail& d, uint32_t nowMs, int64_t wall = 0) {
    int slot = -1;
    for (int i = 0; i < kLossWindowCells; ++i) {
      if (entry[i].valid && entry[i].north == d.north && entry[i].east == d.east) { slot = i; break; }
      if (!entry[i].valid && slot < 0) slot = i;
    }
    if (slot < 0) return false;
    entry[slot] = d;
    receivedMs[slot] = nowMs;
    eventWall[slot] = wall;
    return true;
  }
  // The sector's detail with its age brought up to nowMs; false if none.
  // nowWall (0 unknown) supplies the age of a detail restored without one.
  bool find(int32_t north, int32_t east, uint32_t nowMs, LossDetail& out,
            int64_t nowWall = 0) const {
    for (int i = 0; i < kLossWindowCells; ++i) {
      if (!entry[i].valid || entry[i].north != north || entry[i].east != east) continue;
      out = entry[i];
      if (out.ageSeconds >= 0)
        out.ageSeconds += static_cast<int32_t>((nowMs - receivedMs[i]) / 1000);
      else if (eventWall[i] > 0 && nowWall >= eventWall[i] &&
               nowWall - eventWall[i] < INT32_MAX)
        out.ageSeconds = static_cast<int32_t>(nowWall - eventWall[i]);
      return true;
    }
    return false;
  }
  // When the loss happened on the wall clock: from a live age, or as restored.
  int64_t wallOf(int i, uint32_t nowMs, int64_t nowWall) const {
    if (!entry[i].valid) return 0;
    if (entry[i].ageSeconds >= 0 && nowWall > 0)
      return nowWall - entry[i].ageSeconds - static_cast<int64_t>((nowMs - receivedMs[i]) / 1000);
    return eventWall[i];
  }
};

}  // namespace wdg
