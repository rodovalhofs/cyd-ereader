// test_core — fase 5 (issue #21): regra de "hora válida" do relógio de parede e formato HH:MM.
#include <unity.h>

#include "core/WallClock.h"

using namespace cyd::core;

void setUp() {}
void tearDown() {}

static void test_time_valid_threshold_is_2025() {
  TEST_ASSERT_FALSE(timeIsValid(0));                    // boot sem NTP: 1970
  TEST_ASSERT_FALSE(timeIsValid(86400LL * 365 * 30));   // ~2000
  TEST_ASSERT_FALSE(timeIsValid(kMinValidEpoch - 1));   // 31/12/2024 23:59:59 UTC
  TEST_ASSERT_TRUE(timeIsValid(kMinValidEpoch));        // 01/01/2025 00:00:00 UTC
  TEST_ASSERT_TRUE(timeIsValid(1796083200LL));          // 2026-12-01
  TEST_ASSERT_FALSE(timeIsValid(-5));
}

static void test_format_clock() {
  char out[8];
  TEST_ASSERT_TRUE(formatClock(7, 5, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("07:05", out);
  TEST_ASSERT_TRUE(formatClock(23, 59, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("23:59", out);
  TEST_ASSERT_FALSE(formatClock(24, 0, out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_FALSE(formatClock(10, 60, out, sizeof out));
  char small[5];
  TEST_ASSERT_FALSE(formatClock(10, 10, small, sizeof small));  // "HH:MM" precisa de 6 B
  TEST_ASSERT_EQUAL_STRING("", small);
}

// Validade do certificado (só conferida com a hora do NTP): datas UTC do X.509 contra o epoch.
static void test_cert_dates() {
  TEST_ASSERT_EQUAL_INT64(0, epochOf(CertTime{1970, 1, 1, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(kMinValidEpoch, epochOf(CertTime{2025, 1, 1, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(951868800LL, epochOf(CertTime{2000, 3, 1, 0, 0, 0}));   // depois de 29/02/2000
  TEST_ASSERT_EQUAL_INT64(1709251199LL, epochOf(CertTime{2024, 2, 29, 23, 59, 59}));
  TEST_ASSERT_EQUAL_INT64(4102444800LL, epochOf(CertTime{2100, 1, 1, 0, 0, 0}));  // 2100 não é bissexto
  const CertTime from{2026, 10, 1, 12, 0, 0}, to{2026, 12, 30, 11, 59, 59};
  const int64_t a = epochOf(from), b = epochOf(to);
  TEST_ASSERT_TRUE(certValidAt(from, to, a));
  TEST_ASSERT_TRUE(certValidAt(from, to, b));
  TEST_ASSERT_TRUE(certValidAt(from, to, 1797163200LL));  // 13/12/2026 12:00 UTC
  TEST_ASSERT_FALSE(certValidAt(from, to, a - 1));        // ainda não vale
  TEST_ASSERT_FALSE(certValidAt(from, to, b + 1));        // vencido
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_time_valid_threshold_is_2025);
  RUN_TEST(test_format_clock);
  RUN_TEST(test_cert_dates);
  return UNITY_END();
}
