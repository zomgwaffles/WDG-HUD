#pragma once
// H7.5 packed geo-cache AP levels: "K,P,<level>,<count>[,<level>,<count>]..."
// replaces one ACKed "K,R,<level>,<count>" packet per AP level. Pure and
// header-only so the native tests can cover it. Strict: plain decimal digits,
// no signs, no empty fields, no leading zeros, levels 1..255, counts > 0,
// no level repeated inside one packet. Nothing is applied unless the whole
// packet is valid (the caller applies all pairs or none).

#include <cstdint>

namespace wdg {

constexpr int kMaxPackedLevels = 32;
constexpr const char* kGeoPackQuery = "GEOPACK?";
constexpr const char* kGeoPackReply = "GEOPACK,1";

struct PackedLevels {
  int count = 0;
  int level[kMaxPackedLevels] = {};
  int32_t apCount[kMaxPackedLevels] = {};
};

namespace detail {
// Parses one decimal field ending at ',' or '\0'. Advances p past the digits.
inline bool parsePackedField(const char*& p, int64_t maxValue, int64_t& out) {
  if (*p < '0' || *p > '9') return false;
  if (*p == '0' && p[1] >= '0' && p[1] <= '9') return false; // leading zero
  int64_t value = 0;
  int digits = 0;
  while (*p >= '0' && *p <= '9') {
    value = value * 10 + (*p - '0');
    if (++digits > 10 || value > maxValue) return false;
    ++p;
  }
  out = value;
  return *p == ',' || *p == '\0';
}
}  // namespace detail

// `list` is the text after "K,P,". Returns false (and count 0) on any error.
inline bool parsePackedLevels(const char* list, PackedLevels& out) {
  out = PackedLevels{};
  if (!list || !*list) return false;
  const char* p = list;
  while (true) {
    int64_t level = 0, count = 0;
    if (!detail::parsePackedField(p, 255, level) || level < 1) { out.count = 0; return false; }
    if (*p != ',') { out.count = 0; return false; }  // a level needs its count
    ++p;
    if (!detail::parsePackedField(p, INT32_MAX, count) || count < 1) { out.count = 0; return false; }
    if (out.count >= kMaxPackedLevels) { out.count = 0; return false; }
    for (int i = 0; i < out.count; ++i)
      if (out.level[i] == static_cast<int>(level)) { out.count = 0; return false; }
    out.level[out.count] = static_cast<int>(level);
    out.apCount[out.count] = static_cast<int32_t>(count);
    ++out.count;
    if (*p == '\0') return true;
    ++p;  // ','
    if (*p == '\0') { out.count = 0; return false; }  // trailing comma
  }
}

}  // namespace wdg
