#include <unity.h>
#include "diag/LatencyHistogram.h"
#include "diag/TimingStats.h"
using cyd::diag::LatencyHistogram;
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
static void test_percentile_p50_and_reset() {
  TimingStats s;
  for (uint32_t i = 1; i <= 20; ++i) s.add(i);
  TEST_ASSERT_EQUAL_UINT32(10, s.percentile(50));  // ceil(10)=10
  TEST_ASSERT_EQUAL_UINT32(1, s.percentile(1));    // ceil(0,2)=1 -> 1º
  TEST_ASSERT_EQUAL_UINT32(20, s.percentile(100));
  TEST_ASSERT_EQUAL_UINT32(s.p95(), s.percentile(95));
  s.reset();
  TEST_ASSERT_EQUAL_UINT16(0, s.count());
  TEST_ASSERT_EQUAL_UINT32(0, s.percentile(50));
  TEST_ASSERT_EQUAL_UINT32(0, s.max());
  s.add(7);
  TEST_ASSERT_EQUAL_UINT32(7, s.percentile(50));
  TEST_ASSERT_EQUAL_UINT32(7, s.max());
}
// Bancada serial (issue #3): percentis sobre TODAS as N viradas, não só as últimas 64 do TimingStats.
static void test_histogram_empty_is_zero() {
  LatencyHistogram<512> h(1000);
  TEST_ASSERT_EQUAL_UINT32(0, h.count());
  TEST_ASSERT_EQUAL_UINT32(0, h.percentileUs(50));
  TEST_ASSERT_EQUAL_UINT32(0, h.maxUs());
}
static void test_histogram_covers_all_samples_not_last_64() {
  LatencyHistogram<512> h(1000);
  for (int i = 0; i < 1000; ++i) h.add(100200);  // 100,2 ms
  for (int i = 0; i < 64; ++i) h.add(5000);      // as 64 últimas são rápidas
  TEST_ASSERT_EQUAL_UINT32(1064, h.count());
  TEST_ASSERT_EQUAL_UINT32(100200, h.percentileUs(50));  // balde [100, 101) ms, limitado ao máximo exato
  TEST_ASSERT_EQUAL_UINT32(100200, h.percentileUs(95));
  TEST_ASSERT_EQUAL_UINT32(100200, h.maxUs());
  TEST_ASSERT_EQUAL_UINT32(6000, h.percentileUs(1));  // 1% de 1064 -> 11ª amostra: 5 ms
}
static void test_histogram_nearest_rank_and_overflow_bucket() {
  LatencyHistogram<512> h(1000);
  for (uint32_t i = 1; i <= 1000; ++i) h.add(i * 1000 + 400);  // 1,4 .. 1000,4 ms
  TEST_ASSERT_EQUAL_UINT32(501000, h.percentileUs(50));   // 500ª = 500,4 ms
  TEST_ASSERT_EQUAL_UINT32(1000400, h.percentileUs(95));  // 950ª = 950,4 ms: acima de 512 ms -> o máximo exato
  TEST_ASSERT_EQUAL_UINT32(1000400, h.maxUs());
  TEST_ASSERT_EQUAL_UINT32(489, h.overflow());            // 512,4 .. 1000,4 ms
}
static void test_histogram_never_reports_above_max() {
  LatencyHistogram<128> h(500);  // baldes de 0,5 ms (fases da virada)
  h.add(3200);
  TEST_ASSERT_EQUAL_UINT32(3200, h.percentileUs(50));  // balde [3,0; 3,5) limitado ao máximo
  h.add(9000);
  TEST_ASSERT_EQUAL_UINT32(3500, h.percentileUs(50));
  TEST_ASSERT_EQUAL_UINT32(9000, h.percentileUs(95));
  h.reset();
  TEST_ASSERT_EQUAL_UINT32(0, h.count());
  TEST_ASSERT_EQUAL_UINT32(0, h.maxUs());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_empty);
  RUN_TEST(test_histogram_empty_is_zero);
  RUN_TEST(test_histogram_covers_all_samples_not_last_64);
  RUN_TEST(test_histogram_nearest_rank_and_overflow_bucket);
  RUN_TEST(test_histogram_never_reports_above_max);
  RUN_TEST(test_few_samples);
  RUN_TEST(test_p95_20);
  RUN_TEST(test_wraps_over_64);
  RUN_TEST(test_percentile_p50_and_reset);
  return UNITY_END();
}
