#include "bridge.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static const level_cfg_t C = {
  .pullup_mohm = 220000, .full_mohm = 10000, .empty_mohm = 180000,
  .margin_mohm = 8000, .tau_ms = 5000,
};

static void test_debounce(void)
{
  debounce_t d = {0};
  CHECK(debounce_step(&d, 0x01, 10) == 0);
  CHECK(debounce_step(&d, 0x01, 10) == 0);
  CHECK(debounce_step(&d, 0x01, 10) == 0x01);      /* 30 ms */
  /* a 20 ms gap is ignored, and does not add up with the next one */
  CHECK(debounce_step(&d, 0x00, 20) == 0x01);
  CHECK(debounce_step(&d, 0x01, 10) == 0x01);
  CHECK(debounce_step(&d, 0x00, 20) == 0x01);
  CHECK(debounce_step(&d, 0x00, 10) == 0x00);
  /* inputs are independent */
  debounce_step(&d, 0x80, 20);
  CHECK(debounce_step(&d, 0x82, 10) == 0x80);
  CHECK(debounce_step(&d, 0x82, 20) == 0x82);
}

static void test_resistance(void)
{
  CHECK(level_mohm(220000, 1650, 3300) == 220000); /* half supply = the pull-up */
  CHECK(level_mohm(220000, 0, 3300) == 0);
  CHECK(level_mohm(220000, 3300, 3300) == UINT32_MAX);
  CHECK(level_mohm(220000, 3400, 3300) == UINT32_MAX);
}

static uint8_t once(uint32_t mohm, level_fault_t want)
{
  level_t l = {0};
  uint8_t pct = 0;
  CHECK(level_step(&l, &C, mohm, 100, &pct) == want);
  return pct;
}

static void test_level(void)
{
  CHECK(once(10000, LEVEL_OK) == 100);
  CHECK(once(180000, LEVEL_OK) == 0);
  CHECK(once(95000, LEVEL_OK) == 50);
  /* a little past either end is clamped, further is a fault */
  CHECK(once(2000, LEVEL_OK) == 100);
  CHECK(once(1999, LEVEL_SHORT) == BRIDGE_LEVEL_INVALID);
  CHECK(once(188000, LEVEL_OK) == 0);
  CHECK(once(188001, LEVEL_OPEN) == BRIDGE_LEVEL_INVALID);
  CHECK(once(UINT32_MAX, LEVEL_OPEN) == BRIDGE_LEVEL_INVALID);
}

static void test_smoothing(void)
{
  level_t l = {0};
  uint8_t pct = 0;
  level_step(&l, &C, 95000, 100, &pct);
  CHECK(pct == 50);                                /* first sample, no ramp */
  /* slosh: 1 s at full moves it by about 1 - e^-0.2 of the way */
  for (int i = 0; i < 10; i++) level_step(&l, &C, 10000, 100, &pct);
  CHECK(pct >= 57 && pct <= 61);
  for (int i = 0; i < 400; i++) level_step(&l, &C, 10000, 100, &pct);
  CHECK(pct == 100);
  for (int i = 0; i < 600; i++) level_step(&l, &C, 180000, 100, &pct);
  CHECK(pct == 0);
  /* after a fault it restarts from the first good sample */
  CHECK(level_step(&l, &C, UINT32_MAX, 100, &pct) == LEVEL_OPEN);
  CHECK(level_step(&l, &C, 10000, 100, &pct) == LEVEL_OK && pct == 100);
}

static void test_frame(void)
{
  uint8_t f[BRIDGE_DLC];
  frame_pack(f, 0xA5, LEVEL_OK, 42, 7);
  CHECK(f[0] == 0xA5 && f[1] == 0 && f[2] == 42 && f[7] == 7);
  CHECK((f[3] | f[4] | f[5] | f[6]) == 0);
  frame_pack(f, 0, LEVEL_SHORT, BRIDGE_LEVEL_INVALID, 0);
  CHECK(f[1] == 1 && f[2] == 0xFF);
  frame_pack(f, 0, LEVEL_OPEN, BRIDGE_LEVEL_INVALID, 0);
  CHECK(f[1] == 2);
}

int main(void)
{
  test_debounce();
  test_resistance();
  test_level();
  test_smoothing();
  test_frame();
  printf("all tests passed\n");
  return 0;
}
