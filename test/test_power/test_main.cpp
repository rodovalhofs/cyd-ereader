#include <unity.h>
#include "power/BatteryGauge.h"
#include "power/PowerPolicy.h"
using namespace cyd::power;
void setUp() {}
void tearDown() {}

static PowerConfig cfg() { return {1000, 2000, 5000}; }

static void test_progression() {
  PowerPolicy p(cfg());
  p.onActivity(0);
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(999));
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.tick(1000));
  TEST_ASSERT_EQUAL(PowerState::ScreenOff, p.tick(2000));
  TEST_ASSERT_EQUAL(PowerState::DeepSleep, p.tick(5000));
}
static void test_activity_resets() {
  PowerPolicy p(cfg());
  p.tick(1500);
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.state());
  p.onActivity(1500);
  TEST_ASSERT_EQUAL(PowerState::Active, p.state());
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(2400));
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.tick(2500));
}
static void test_zero_is_never() {
  PowerPolicy p({0, 0, 0});
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(0xFFFFFFF0u));
  PowerPolicy q({1000, 0, 0});
  TEST_ASSERT_EQUAL(PowerState::Dimmed, q.tick(100000));
}
static void test_wake_touch() {
  PowerPolicy p(cfg());
  p.onActivity(0);
  TEST_ASSERT_EQUAL(PowerState::ScreenOff, p.tick(2500));
  p.onActivity(2600);
  TEST_ASSERT_TRUE(p.consumeWakeTouch());
  TEST_ASSERT_FALSE(p.consumeWakeTouch());
  p.tick(3000);
  p.onActivity(3100);  // estava Active: toque normal (vira a página)
  TEST_ASSERT_FALSE(p.consumeWakeTouch());
}
// ADR-0010 §8: "Qualquer toque em Escurecido ou Tela apagada volta a Ativo, sem virar a página."
static void test_touch_while_dimmed_only_wakes() {
  PowerPolicy p(cfg());
  p.onActivity(0);
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.tick(1500));
  TEST_ASSERT_EQUAL(PowerState::Active, p.onActivity(1600));
  TEST_ASSERT_TRUE(p.consumeWakeTouch());   // o toque só acende a tela
  TEST_ASSERT_FALSE(p.consumeWakeTouch());  // marca limpa
  p.onActivity(1700);                       // já Active: o próximo toque vira a página
  TEST_ASSERT_FALSE(p.consumeWakeTouch());
}
static void test_uint32_overflow() {
  PowerPolicy p(cfg());
  p.onActivity(0xFFFFFC00u);               // 1024 ms antes do overflow
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(0xFFFFFF00u));
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.tick(0x100u));  // 1280 ms depois
}
static void test_battery_divider_and_percent() {
  BatteryGauge g(2000, 3500, 3300);
  BatteryReading r = g.update(2100);  // 4200 mV
  TEST_ASSERT_EQUAL_UINT16(4200, r.cellMv);
  TEST_ASSERT_EQUAL_UINT8(100, r.percent);
  TEST_ASSERT_FALSE(r.low);
  TEST_ASSERT_FALSE(r.critical);
}
static void test_battery_thresholds() {
  BatteryGauge g(2000, 3500, 3300);
  BatteryReading r = g.update(1700);  // 3400
  TEST_ASSERT_TRUE(r.low);
  TEST_ASSERT_FALSE(r.critical);
  BatteryGauge h(2000, 3500, 3300);
  r = h.update(1600);  // 3200
  TEST_ASSERT_TRUE(r.low);
  TEST_ASSERT_TRUE(r.critical);
  TEST_ASSERT_EQUAL_UINT8(0, r.percent);
}
static void test_battery_average_and_monotonic() {
  BatteryGauge g(2000, 3500, 3300);
  for (int i = 0; i < 8; ++i) g.update(1900);  // 3800
  BatteryReading r = g.update(2100);           // média 3850 (janela 8)
  TEST_ASSERT_UINT16_WITHIN(1, 3850, r.cellMv);
  uint8_t prev = 0;
  for (uint16_t mv = 1500; mv <= 2200; mv += 10) {
    BatteryGauge t(2000, 3500, 3300);
    uint8_t p = t.update(mv).percent;
    TEST_ASSERT_TRUE(p >= prev);
    prev = p;
  }
}
int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_progression);
  RUN_TEST(test_activity_resets);
  RUN_TEST(test_zero_is_never);
  RUN_TEST(test_wake_touch);
  RUN_TEST(test_touch_while_dimmed_only_wakes);
  RUN_TEST(test_uint32_overflow);
  RUN_TEST(test_battery_divider_and_percent);
  RUN_TEST(test_battery_thresholds);
  RUN_TEST(test_battery_average_and_monotonic);
  return UNITY_END();
}
