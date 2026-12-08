#include <unity.h>
#include "LossWindow.h"

using wdg::LossWindow;
using wdg::parseLossWindow;

void setUp() {}
void tearDown() {}

// North row first, west to east: index 0 is (center+2 north, center-2 east).
void test_parses_window_and_maps_corners() {
  LossWindow w;
  TEST_ASSERT_TRUE(parseLossWindow("LOSS,1963,-3825,4000000000001000000000002", w));
  TEST_ASSERT_TRUE(w.valid);
  TEST_ASSERT_EQUAL(1963, w.centerNorth);
  TEST_ASSERT_EQUAL(-3825, w.centerEast);
  TEST_ASSERT_EQUAL(4, w.levelAt(1965, -3827));  // north-west corner
  TEST_ASSERT_EQUAL(1, w.levelAt(1963, -3825));  // center (index 12)
  TEST_ASSERT_EQUAL(2, w.levelAt(1961, -3823));  // south-east corner
  TEST_ASSERT_EQUAL(0, w.levelAt(1965, -3826));
}

void test_outside_window_is_zero() {
  LossWindow w;
  TEST_ASSERT_TRUE(parseLossWindow("LOSS,10,10,4444444444444444444444444", w));
  TEST_ASSERT_EQUAL(4, w.levelAt(12, 12));
  TEST_ASSERT_EQUAL(0, w.levelAt(13, 10));
  TEST_ASSERT_EQUAL(0, w.levelAt(10, 7));
  TEST_ASSERT_EQUAL(0, LossWindow{}.levelAt(10, 10));  // never received
}

void test_rejects_malformed_and_keeps_previous() {
  LossWindow w;
  TEST_ASSERT_TRUE(parseLossWindow("LOSS,1,2,1111111111111111111111111", w));
  TEST_ASSERT_FALSE(parseLossWindow("LOSS,1,2,111111111111111111111111", w));    // 24 digits
  TEST_ASSERT_FALSE(parseLossWindow("LOSS,1,2,11111111111111111111111111", w));  // 26 digits
  TEST_ASSERT_FALSE(parseLossWindow("LOSS,1,2,1111111111111111111111115", w));   // level 5
  TEST_ASSERT_FALSE(parseLossWindow("LOSS,1,2,111111111111111111111111x", w));
  TEST_ASSERT_FALSE(parseLossWindow("LOSS,1,1111111111111111111111111", w));
  TEST_ASSERT_FALSE(parseLossWindow("LOSS?", w));
  TEST_ASSERT_EQUAL(1, w.centerNorth);
  TEST_ASSERT_EQUAL(1, w.levelAt(1, 2));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_window_and_maps_corners);
  RUN_TEST(test_outside_window_is_zero);
  RUN_TEST(test_rejects_malformed_and_keeps_previous);
  return UNITY_END();
}
