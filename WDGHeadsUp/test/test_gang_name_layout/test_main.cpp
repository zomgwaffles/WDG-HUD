#include <unity.h>
#include <string>
#include "GangNameLayout.h"
using namespace wdg;

// OPERATOR limits: 27 chars at size 2, 54 chars at size 1 (both 324 px).
static constexpr size_t kSize2 = 27;
static constexpr size_t kSize1 = 54;
static constexpr int kPanel = 410;

static GangNameLayout lay(const std::string& s) {
  return layoutGangName(s.c_str(), kSize2, kSize1);
}

static std::string line1(const std::string& s, const GangNameLayout& l) {
  return s.substr(0, l.line1Len);
}
static std::string line2(const std::string& s, const GangNameLayout& l) {
  return l.twoLines() ? s.substr(l.line2Start, l.line2Len) : std::string();
}

// Every line must fit horizontally on the 410 px panel with a non-negative x.
static void assertFits(const std::string& s) {
  const GangNameLayout l = lay(s);
  const size_t limit = l.textSize == 2 ? kSize2 : kSize1;
  TEST_ASSERT_TRUE(l.line1Len <= limit);
  TEST_ASSERT_TRUE(l.line2Len <= limit);
  const int glyph = 6 * l.textSize;
  TEST_ASSERT_TRUE(kPanel - static_cast<int>(l.line1Len) * glyph >= 0);
  TEST_ASSERT_TRUE(kPanel - static_cast<int>(l.line2Len) * glyph >= 0);
}

void test_short_name_single_line_size2() {
  const std::string s = "NEON RATS";
  const GangNameLayout l = lay(s);
  TEST_ASSERT_EQUAL(2, l.textSize);
  TEST_ASSERT_FALSE(l.twoLines());
  TEST_ASSERT_EQUAL_STRING("NEON RATS", line1(s, l).c_str());
}

void test_spaced_name_balanced_two_lines_size2() {
  const std::string s = "THE MIDNIGHT PACKET SNIFFERS";  // 28 chars
  const GangNameLayout l = lay(s);
  TEST_ASSERT_EQUAL(2, l.textSize);
  TEST_ASSERT_TRUE(l.twoLines());
  TEST_ASSERT_EQUAL_STRING("THE MIDNIGHT", line1(s, l).c_str());
  TEST_ASSERT_EQUAL_STRING("PACKET SNIFFERS", line2(s, l).c_str());
}

void test_unbroken_name_up_to_16_stays_size2_single_line() {
  const std::string s(16, 'X');
  const GangNameLayout l = lay(s);
  TEST_ASSERT_EQUAL(2, l.textSize);
  TEST_ASSERT_FALSE(l.twoLines());
  assertFits(s);
}

// Approved G5A22 behavior, unchanged: an unbroken 17-54 char name is one
// size-1 line (it cannot be word-wrapped at size 2).
void test_unbroken_name_17_to_54_is_size1_single_line() {
  for (size_t n = 17; n <= 54; ++n) {
    const std::string s(n, 'W');
    const GangNameLayout l = lay(s);
    TEST_ASSERT_EQUAL(1, l.textSize);
    TEST_ASSERT_FALSE(l.twoLines());
    TEST_ASSERT_EQUAL(n, l.line1Len);
  }
}

void test_unbroken_name_over_54_splits_and_keeps_every_char() {
  // Regression: these previously drew as one line wider than the panel.
  for (size_t n = 55; n <= 96; ++n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) s.push_back(static_cast<char>('A' + i % 26));
    const GangNameLayout l = lay(s);
    TEST_ASSERT_EQUAL(1, l.textSize);
    TEST_ASSERT_TRUE(l.twoLines());
    TEST_ASSERT_EQUAL_STRING(s.c_str(), (line1(s, l) + line2(s, l)).c_str());
    assertFits(s);
  }
}

void test_long_word_with_short_tail_falls_back_to_hard_split() {
  // A space exists, but no whole-word split keeps both lines <= 54.
  const std::string s = std::string(60, 'Q') + " GG";
  const GangNameLayout l = lay(s);
  TEST_ASSERT_EQUAL(1, l.textSize);
  TEST_ASSERT_TRUE(l.twoLines());
  assertFits(s);
}

void test_every_length_and_shape_fits() {
  for (size_t n = 0; n <= 96; ++n) {
    assertFits(std::string(n, 'M'));
    std::string spaced;
    for (size_t i = 0; i < n; ++i) spaced.push_back(i % 7 == 6 ? ' ' : 'K');
    assertFits(spaced);
  }
}

void test_null_and_empty_are_safe() {
  const GangNameLayout a = layoutGangName(nullptr, kSize2, kSize1);
  TEST_ASSERT_EQUAL(0, a.line1Len);
  TEST_ASSERT_FALSE(a.twoLines());
  const GangNameLayout b = lay("");
  TEST_ASSERT_EQUAL(0, b.line1Len);
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_short_name_single_line_size2);
  RUN_TEST(test_spaced_name_balanced_two_lines_size2);
  RUN_TEST(test_unbroken_name_up_to_16_stays_size2_single_line);
  RUN_TEST(test_unbroken_name_17_to_54_is_size1_single_line);
  RUN_TEST(test_unbroken_name_over_54_splits_and_keeps_every_char);
  RUN_TEST(test_long_word_with_short_tail_falls_back_to_hard_split);
  RUN_TEST(test_every_length_and_shape_fits);
  RUN_TEST(test_null_and_empty_are_safe);
  return UNITY_END();
}
