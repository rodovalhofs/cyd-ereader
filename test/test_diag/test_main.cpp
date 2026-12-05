#include <unity.h>
#include "diag/TimingStats.h"
using cyd::diag::TimingStats;
void setUp() {}
void tearDown() {}

static void test_empty() {
  TimingStats s;
  TEST_ASSERT_EQUAL_UINT32(0, s.p95());
  TEST_ASSERT_EQUAL_UINT32(0, s.max());
  TEST_ASSERT_EQUAL_UINT16(0, s.count());
}
static void test_few_samples() {
  TimingStats s;
  for (uint32_t i = 1; i <= 10; ++i) s.add(i * 10);
  TEST_ASSERT_EQUAL_UINT16(10, s.count());
  TEST_ASSERT_EQUAL_UINT32(100, s.last());
  TEST_ASSERT_EQUAL_UINT32(100, s.max());
  TEST_ASSERT_EQUAL_UINT32(100, s.p95());  // ceil(9,5)=10
}
static void test_p95_20() {
  TimingStats s;
  for (uint32_t i = 1; i <= 20; ++i) s.add(i);
  TEST_ASSERT_EQUAL_UINT32(19, s.p95());  // ceil(19)=19
}
static void test_wraps_over_64() {
  TimingStats s;
  s.add(9999);  // sai do anel após 64 novas
  for (uint32_t i = 1; i <= 64; ++i) s.add(i);
  TEST_ASSERT_EQUAL_UINT16(65, s.count());
  TEST_ASSERT_EQUAL_UINT32(64, s.max());
  TEST_ASSERT_EQUAL_UINT32(64, s.last());
  TEST_ASSERT_EQUAL_UINT32(61, s.p95());  // ceil(60,8)=61
}
int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_empty);
  RUN_TEST(test_few_samples);
  RUN_TEST(test_p95_20);
  RUN_TEST(test_wraps_over_64);
  return UNITY_END();
}
