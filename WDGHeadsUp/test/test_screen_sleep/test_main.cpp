#include <unity.h>
#include "ScreenSleepPolicy.h"
using namespace wdg;
using A = ScreenSleepPolicy::Action;

static constexpr uint32_t T = ScreenSleepPolicy::kTimeoutMs;

void test_sleeps_after_timeout_when_disconnected() {
  ScreenSleepPolicy p(1000);
  TEST_ASSERT_EQUAL(A::None, p.update(1000 + T - 1, false, false));
  TEST_ASSERT_FALSE(p.asleep());
  TEST_ASSERT_EQUAL(A::Sleep, p.update(1000 + T, false, false));
  TEST_ASSERT_TRUE(p.asleep());
  // Sleep is reported once, not on every loop.
  TEST_ASSERT_EQUAL(A::None, p.update(1000 + T + 500, false, false));
}

void test_never_sleeps_while_connected() {
  ScreenSleepPolicy p(0);
  for (uint32_t t = 0; t <= 10 * T; t += 1000)
    TEST_ASSERT_EQUAL(A::None, p.update(t, true, false));
  TEST_ASSERT_FALSE(p.asleep());
}

void test_timer_starts_at_disconnect() {
  ScreenSleepPolicy p(0);
  p.update(5 * T, true, false);  // connected for a long time
  TEST_ASSERT_EQUAL(A::None, p.update(5 * T + 1, false, false));
  TEST_ASSERT_EQUAL(A::None, p.update(6 * T - 1, false, false));
  TEST_ASSERT_EQUAL(A::Sleep, p.update(6 * T, false, false));
}

void test_activity_resets_timer() {
  ScreenSleepPolicy p(0);
  TEST_ASSERT_EQUAL(A::None, p.update(T - 10, false, true));
  TEST_ASSERT_EQUAL(A::None, p.update(2 * T - 11, false, false));
  TEST_ASSERT_EQUAL(A::Sleep, p.update(2 * T - 10, false, false));
}

void test_touch_or_connection_wakes() {
  ScreenSleepPolicy p(0);
  p.update(T, false, false);
  TEST_ASSERT_TRUE(p.asleep());
  TEST_ASSERT_EQUAL(A::Wake, p.update(T + 100, false, true));
  TEST_ASSERT_FALSE(p.asleep());
  TEST_ASSERT_EQUAL(A::Sleep, p.update(2 * T + 100, false, false));
  TEST_ASSERT_EQUAL(A::Wake, p.update(2 * T + 200, true, false));
}

void test_millis_wraparound() {
  const uint32_t start = 0xFFFFFFFFu - 1000;
  ScreenSleepPolicy p(start);
  TEST_ASSERT_EQUAL(A::None, p.update(start + 2000, false, false));  // wrapped
  TEST_ASSERT_EQUAL(A::Sleep, p.update(start + T, false, false));
}

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_sleeps_after_timeout_when_disconnected);
  RUN_TEST(test_never_sleeps_while_connected);
  RUN_TEST(test_timer_starts_at_disconnect);
  RUN_TEST(test_activity_resets_timer);
  RUN_TEST(test_touch_or_connection_wakes);
  RUN_TEST(test_millis_wraparound);
  return UNITY_END();
}
