#include <unity.h>
#include <cstdio>
#include <cstring>
#include "GeoPackedLevels.h"
using namespace wdg;

void test_parses_several_pairs() {
  PackedLevels p;
  TEST_ASSERT_TRUE(parsePackedLevels("1,12,7,3,255,2147483647", p));
  TEST_ASSERT_EQUAL(3, p.count);
  TEST_ASSERT_EQUAL(1, p.level[0]);   TEST_ASSERT_EQUAL(12, p.apCount[0]);
  TEST_ASSERT_EQUAL(7, p.level[1]);   TEST_ASSERT_EQUAL(3, p.apCount[1]);
  TEST_ASSERT_EQUAL(255, p.level[2]); TEST_ASSERT_EQUAL(2147483647, p.apCount[2]);
}

void test_single_pair() {
  PackedLevels p;
  TEST_ASSERT_TRUE(parsePackedLevels("42,1", p));
  TEST_ASSERT_EQUAL(1, p.count);
}

void test_rejects_bad_ranges() {
  PackedLevels p;
  TEST_ASSERT_FALSE(parsePackedLevels("0,5", p));          // level 0
  TEST_ASSERT_FALSE(parsePackedLevels("256,5", p));        // level > 255
  TEST_ASSERT_FALSE(parsePackedLevels("3,0", p));          // count 0 is never sent
  TEST_ASSERT_FALSE(parsePackedLevels("3,2147483648", p)); // count > INT32_MAX
  TEST_ASSERT_EQUAL(0, p.count);
}

void test_rejects_malformed_text() {
  PackedLevels p;
  const char* bad[] = {"", "5", "5,", ",5", "5,6,", "5,6,7", "5,,6", "-5,6",
                       "+5,6", "5,-6", "05,6", "5,06", "5,6 ", " 5,6", "5,6;7,8",
                       "5,6,5,9" /* repeated level */};
  for (const char* s : bad) {
    TEST_ASSERT_FALSE_MESSAGE(parsePackedLevels(s, p), s);
    TEST_ASSERT_EQUAL(0, p.count);
  }
  TEST_ASSERT_FALSE(parsePackedLevels(nullptr, p));
}

void test_caps_pair_limit() {
  // kMaxPackedLevels pairs fit; one more is refused (all or nothing).
  char buf[512] = {};
  for (int i = 1; i <= kMaxPackedLevels; ++i) {
    char pair[16];
    snprintf(pair, sizeof pair, "%s%d,1", i == 1 ? "" : ",", i);
    strcat(buf, pair);
  }
  PackedLevels p;
  TEST_ASSERT_TRUE(parsePackedLevels(buf, p));
  TEST_ASSERT_EQUAL(kMaxPackedLevels, p.count);
  strcat(buf, ",200,1");
  TEST_ASSERT_FALSE(parsePackedLevels(buf, p));
  TEST_ASSERT_EQUAL(0, p.count);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_several_pairs);
  RUN_TEST(test_single_pair);
  RUN_TEST(test_rejects_bad_ranges);
  RUN_TEST(test_rejects_malformed_text);
  RUN_TEST(test_caps_pair_limit);
  return UNITY_END();
}
