#pragma once
// H2: deterministic 1-2 line layout for gang names on the watch.
// Pure logic (no graphics) so the native test environment can cover it.
#include <cstddef>
#include <cstring>

namespace wdg {

struct GangNameLayout {
  int textSize = 2;        // Arduino built-in font scale: 2 (12 px) or 1 (6 px).
  size_t line1Len = 0;     // Characters of line 1, starting at name[0].
  size_t line2Start = 0;   // Offset of line 2 in name (valid if line2Len > 0).
  size_t line2Len = 0;     // 0 = single line.
  bool twoLines() const { return line2Len > 0; }
};

// Balanced whole-word split: index of the space ending line 1, or 0 if no
// space gives two lines that both fit within `limit` characters.
inline size_t balancedWordSplit(const char* name, size_t len, size_t limit) {
  size_t best = 0, bestDiff = len + 1;
  for (size_t i = 1; i + 1 < len; ++i) {
    if (name[i] != ' ' || name[i - 1] == ' ') continue;
    size_t start2 = i + 1;
    while (start2 < len && name[start2] == ' ') ++start2;
    if (start2 == len) continue;
    const size_t len2 = len - start2;
    if (i > limit || len2 > limit) continue;
    const size_t diff = i > len2 ? i - len2 : len2 - i;
    if (!best || diff < bestDiff) { best = i; bestDiff = diff; }
  }
  return best;
}

// Same rules as the approved G5A22 OPERATOR layout for every name that already
// fit, plus a last-resort fallback: a name too long for one size-1 line with no
// usable word break is split in the middle (two balanced size-1 lines). Neither
// line ever exceeds maxCharsSize1, so text can no longer run off-screen.
inline GangNameLayout layoutGangName(const char* name, size_t maxCharsSize2,
                                     size_t maxCharsSize1,
                                     size_t wrapThreshold = 16) {
  GangNameLayout out;
  const size_t len = name ? strlen(name) : 0;
  out.line1Len = len;
  if (len == 0) return out;

  size_t split = 0;
  if (len > wrapThreshold) {
    split = balancedWordSplit(name, len, maxCharsSize2);
    if (!split) {
      out.textSize = 1;
      split = balancedWordSplit(name, len, maxCharsSize1);
    }
  }
  if (!split && len > maxCharsSize2) out.textSize = 1;

  if (split) {
    size_t start2 = split + 1;
    while (start2 < len && name[start2] == ' ') ++start2;
    out.line1Len = split;
    out.line2Start = start2;
    out.line2Len = len - start2;
    return out;
  }
  if (len <= maxCharsSize1) return out;  // Fits on one line at size 1.

  // Last resort for long unbroken names: hard split near the middle.
  out.textSize = 1;
  size_t mid = (len + 1) / 2;
  if (mid > maxCharsSize1) mid = maxCharsSize1;
  out.line1Len = mid;
  out.line2Start = mid;
  while (out.line2Start < len && name[out.line2Start] == ' ') ++out.line2Start;
  out.line2Len = len - out.line2Start;
  if (out.line2Len > maxCharsSize1) out.line2Len = maxCharsSize1;  // Clamp.
  if (out.line2Len == 0) out.line2Start = 0;
  return out;
}

}  // namespace wdg
