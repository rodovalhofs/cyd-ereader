#include <unity.h>
#include "power/AutoBrightness.h"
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
// Regressão (0.7.0): o App lê `now` no início da volta e o toque marca atividade com um millis() posterior
// (gravar as configurações leva ms). tick(now) com now < última atividade não pode virar "inativo há 49 dias".
static void test_tick_before_last_activity_is_not_idle() {
  PowerPolicy p(cfg());
  p.onActivity(10000);
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(9990));
  TEST_ASSERT_EQUAL(PowerState::Active, p.tick(10000));
  TEST_ASSERT_EQUAL(PowerState::Dimmed, p.tick(11000));
  // o mesmo atravessando o estouro do uint32
  PowerPolicy q(cfg());
  q.onActivity(5);
  TEST_ASSERT_EQUAL(PowerState::Active, q.tick(0xFFFFFFF0u));
  TEST_ASSERT_EQUAL(PowerState::Dimmed, q.tick(1005));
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
// ---- Brilho automático pelo LDR (fase 2b) ----
static AutoBrightnessConfig ldrCfg() { return {100, 2500, 10, 80}; }  // claro = 100, escuro = 2500 (CYD)

static void test_ldr_mapping_endpoints_and_middle() {
  const AutoBrightnessConfig c = ldrCfg();
  TEST_ASSERT_EQUAL_UINT8(80, ldrToBrightness(100, c));   // luz forte -> máximo
  TEST_ASSERT_EQUAL_UINT8(80, ldrToBrightness(0, c));     // além da referência clara
  TEST_ASSERT_EQUAL_UINT8(10, ldrToBrightness(2500, c));  // escuro -> mínimo
  TEST_ASSERT_EQUAL_UINT8(10, ldrToBrightness(4095, c));
  TEST_ASSERT_EQUAL_UINT8(45, ldrToBrightness(1300, c));  // meio do caminho
}

static void test_ldr_mapping_either_direction_and_degenerate() {
  // Sensor no sentido contrário (mais luz = leitura maior): a interpolação segue as referências.
  const AutoBrightnessConfig inv{3000, 200, 5, 100};
  TEST_ASSERT_EQUAL_UINT8(100, ldrToBrightness(3500, inv));
  TEST_ASSERT_EQUAL_UINT8(5, ldrToBrightness(100, inv));
  const AutoBrightnessConfig same{500, 500, 10, 70};
  TEST_ASSERT_EQUAL_UINT8(70, ldrToBrightness(9, same));  // sem calibração útil: brilho manual
  const AutoBrightnessConfig crossed{100, 2500, 90, 40};   // mínimo > máximo: limita ao máximo
  TEST_ASSERT_EQUAL_UINT8(40, ldrToBrightness(2500, crossed));
}

static void test_auto_brightness_filters_and_hysteresis() {
  AutoBrightness a(ldrCfg());
  uint8_t pct = 0;
  TEST_ASSERT_TRUE(a.update(100, pct));  // 1ª amostra sempre aplica
  TEST_ASSERT_EQUAL_UINT8(80, pct);
  // Sombra rápida de uma amostra: o filtro (1/4) anda pouco; abaixo da histerese nada muda.
  TEST_ASSERT_FALSE(a.update(250, pct));
  TEST_ASSERT_EQUAL_UINT8(80, a.current());
  // Escurecendo de vez: converge para o mínimo em poucas amostras e para de mudar lá.
  int changes = 0;
  for (int i = 0; i < 40; ++i)
    if (a.update(2500, pct)) ++changes;
  TEST_ASSERT_EQUAL_UINT8(10, a.current());
  TEST_ASSERT_TRUE(changes >= 2 && changes <= 20);
  TEST_ASSERT_FALSE(a.update(2500, pct));
}

static void test_auto_brightness_new_config_applies_next_sample() {
  AutoBrightness a(ldrCfg());
  uint8_t pct = 0;
  a.update(100, pct);
  a.setConfig({100, 2500, 10, 50});  // usuário baixou o máximo no slider
  TEST_ASSERT_TRUE(a.update(100, pct));
  TEST_ASSERT_EQUAL_UINT8(50, pct);
}

// ---- Bateria: só mostrar leitura plausível (fase 2b) ----
static void test_battery_plausible_needs_samples_range_and_stability() {
  BatteryGauge g(2000, 3500, 3300);
  for (int i = 0; i < 3; ++i) g.update(1900);
  TEST_ASSERT_FALSE(g.plausible());  // poucas amostras
  g.update(1900);
  TEST_ASSERT_TRUE(g.plausible());   // 3,8 V estável
  BatteryGauge floating(2000, 3500, 3300);  // GPIO35 sem divisor: perto de 0 ou oscilando
  for (int i = 0; i < 8; ++i) floating.update(i % 2 ? 140 : 2300);
  TEST_ASSERT_FALSE(floating.plausible());
  BatteryGauge zero(2000, 3500, 3300);
  for (int i = 0; i < 8; ++i) zero.update(0);
  TEST_ASSERT_FALSE(zero.plausible());
  BatteryGauge high(2000, 3500, 3300);  // 4,9 V: não é uma célula 1S
  for (int i = 0; i < 8; ++i) high.update(2450);
  TEST_ASSERT_FALSE(high.plausible());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_progression);
  RUN_TEST(test_activity_resets);
  RUN_TEST(test_zero_is_never);
  RUN_TEST(test_wake_touch);
  RUN_TEST(test_touch_while_dimmed_only_wakes);
  RUN_TEST(test_uint32_overflow);
  RUN_TEST(test_tick_before_last_activity_is_not_idle);
  RUN_TEST(test_ldr_mapping_endpoints_and_middle);
  RUN_TEST(test_ldr_mapping_either_direction_and_degenerate);
  RUN_TEST(test_auto_brightness_filters_and_hysteresis);
  RUN_TEST(test_auto_brightness_new_config_applies_next_sample);
  RUN_TEST(test_battery_plausible_needs_samples_range_and_stability);
  RUN_TEST(test_battery_divider_and_percent);
  RUN_TEST(test_battery_thresholds);
  RUN_TEST(test_battery_average_and_monotonic);
  return UNITY_END();
}
