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

void test_parses_loss_detail() {
  wdg::LossDetail d;
  TEST_ASSERT_TRUE(wdg::parseLossDetail(
      "LOSSD,1963,-3825,L,61,3,420,63488,7200,RED BARON,BLUE CREW", d));
  TEST_ASSERT_EQUAL_INT32(1963, d.north);
  TEST_ASSERT_EQUAL_INT32(-3825, d.east);
  TEST_ASSERT_TRUE(d.lost);
  TEST_ASSERT_EQUAL_INT32(61, d.apsLost);
  TEST_ASSERT_EQUAL_INT32(3, d.flips);
  TEST_ASSERT_EQUAL_INT32(420, d.ownerAps);
  TEST_ASSERT_EQUAL_INT32(63488, d.attackerColor);
  TEST_ASSERT_EQUAL_INT32(7200, d.ageSeconds);
  TEST_ASSERT_EQUAL_STRING("RED BARON", d.owner);
  TEST_ASSERT_EQUAL_STRING("BLUE CREW", d.attacker);

  wdg::LossDetail s;
  TEST_ASSERT_TRUE(wdg::parseLossDetail("LOSSD,-5,7,S,12,1,99,-,-,OURS,", s));
  TEST_ASSERT_FALSE(s.lost);
  TEST_ASSERT_EQUAL_INT32(-1, s.attackerColor);
  TEST_ASSERT_EQUAL_INT32(-1, s.ageSeconds);
  TEST_ASSERT_EQUAL_STRING("", s.attacker);
}

void test_rejects_malformed_loss_detail() {
  wdg::LossDetail d;
  d.apsLost = 77;
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,X,1,1,1,-,-,A,B", d));          // status
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,L,1,1,1,-,-,A", d));            // field missing
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,L,1,1,1,-,-,A,B,C", d));        // comma in a name
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,L,-1,1,1,-,-,A,B", d));         // negative AP
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,L,1,1,1,70000,-,A,B", d));      // color
  TEST_ASSERT_FALSE(wdg::parseLossDetail("LOSSD,1,2,L,1,1,1,-,-,,B", d));           // no owner
  TEST_ASSERT_FALSE(wdg::parseLossDetail(
      "LOSSD,1,2,L,1,1,1,-,-,ABCDEFGHIJKLMNOPQRSTUVWXY,B", d));                      // 25 chars
  TEST_ASSERT_EQUAL_INT32(77, d.apsLost);
}

void test_detail_table_replaces_and_ages() {
  wdg::LossDetailTable table;
  wdg::LossDetail d;
  TEST_ASSERT_TRUE(wdg::parseLossDetail("LOSSD,10,20,L,61,3,420,-,60,A,B", d));
  TEST_ASSERT_TRUE(table.put(d, 1000));
  d.apsLost = 99;
  TEST_ASSERT_TRUE(table.put(d, 1000));  // same sector: replaced
  wdg::LossDetail found;
  TEST_ASSERT_TRUE(table.find(10, 20, 31000, found));
  TEST_ASSERT_EQUAL_INT32(99, found.apsLost);
  TEST_ASSERT_EQUAL_INT32(90, found.ageSeconds);  // 60 s + 30 s since arrival
  TEST_ASSERT_FALSE(table.find(10, 21, 31000, found));
  for (int i = 0; i < wdg::kLossWindowCells - 1; ++i) {
    d.east = 100 + i;
    TEST_ASSERT_TRUE(table.put(d, 0));
  }
  d.east = 999;
  TEST_ASSERT_FALSE(table.put(d, 0));  // 25 sectors at most
  table.clear();
  TEST_ASSERT_FALSE(table.find(10, 20, 0, found));
}

// H8.55: a detail restored after a reboot has no live age until the HUD
// knows the wall-clock time again; then its age comes from the event time.
void test_detail_wall_clock_age() {
  wdg::LossDetailTable live;
  wdg::LossDetail d;
  TEST_ASSERT_TRUE(wdg::parseLossDetail("LOSSD,10,20,L,61,3,420,-,60,A,B", d));
  TEST_ASSERT_TRUE(live.put(d, 1000));
  // Saved 30 s after arrival, at wall second 5000: the loss happened at 4910.
  TEST_ASSERT_EQUAL_INT64(4910, live.wallOf(0, 31000, 5000));
  TEST_ASSERT_EQUAL_INT64(0, live.wallOf(0, 31000, 0));  // clock unknown

  wdg::LossDetailTable restored;
  d.ageSeconds = -1;
  TEST_ASSERT_TRUE(restored.put(d, 0, 4910));
  wdg::LossDetail found;
  TEST_ASSERT_TRUE(restored.find(10, 20, 500000, found));
  TEST_ASSERT_EQUAL_INT32(-1, found.ageSeconds);  // no clock yet: no age shown
  TEST_ASSERT_TRUE(restored.find(10, 20, 500000, found, 8510));
  TEST_ASSERT_EQUAL_INT32(3600, found.ageSeconds);
  TEST_ASSERT_EQUAL_INT64(4910, restored.wallOf(0, 500000, 8510));
  restored.clear();
  TEST_ASSERT_FALSE(restored.find(10, 20, 500000, found, 8510));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parses_window_and_maps_corners);
  RUN_TEST(test_outside_window_is_zero);
  RUN_TEST(test_rejects_malformed_and_keeps_previous);
  RUN_TEST(test_parses_loss_detail);
  RUN_TEST(test_rejects_malformed_loss_detail);
  RUN_TEST(test_detail_table_replaces_and_ages);
  RUN_TEST(test_detail_wall_clock_age);
  return UNITY_END();
}
