#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hall_pll.h"
#include "hall_pll_log.h"

#define PERIOD 8400U
#define EDGE_PERIOD (25U * PERIOD)

static uint32_t now = UINT32_MAX - 3U * PERIOD;
static HallEncoderSnapshot hall = {
  .timer_tick_hz = 84000000U, .pole_pairs = 7U, .sector_valid = true, .stopped = true
};

static HallPllDiagnostics sample(void)
{
  HallPllDiagnostics s;
  HallPll_GetDiagnostics(&s);
  return s;
}

static void tick(void)
{
  now += PERIOD;
  assert(HallPll_Update(&hall, now) == HALL_PLL_OK);
}

static void edge(unsigned periods, HallEncoderDirection direction, bool interval_valid)
{
  for (unsigned i = 1U; i < periods; ++i) tick();
  uint8_t previous = hall.sector;
  hall.sector = (hall.sector + (direction == HALL_ENCODER_DIRECTION_FORWARD ? 1U : 5U)) % 6U;
  if (hall.timestamp_valid && hall.previous_sector == hall.sector) ++hall.reversals;
  hall.previous_sector = previous;
  hall.last_transition_tick = now + PERIOD / 2U;
  hall.interval_ticks = periods * PERIOD;
  hall.timestamp_valid = true;
  hall.interval_valid = interval_valid;
  hall.stopped = false;
  ++hall.valid_transitions;
  tick();
}

#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
static bool check_line(const char *line, size_t n)
{
  assert(n > 4U && line[n - 1U] == '\n');
  assert(strncmp(line, "151 WARNING", 11) == 0);
  return true;
}
#endif

int main(void)
{
#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
  HallPll_LogSetDetails(0x80U | HALL_PLL_DETAIL_GAIN);
  HallPll_LogDrain(check_line);
#endif
  HallPllConfig config = {.max_electrical_rad_s = 500.0f,
    .reject_rad = 0.4f, .max_prediction_ms = 300U};
  assert(HallPll_Init(&config, &hall, now) == HALL_PLL_BAD_CONFIG);
  for (unsigned i = 0U; i < 6U; ++i)
    config.forward_rad[i] = HALL_PLL_TAU * (float)i / 6.0f;
  assert(HallPll_Init(&config, &hall, now) == HALL_PLL_OK);
  assert(sample().mode == HALL_PLL_SECTOR_ONLY);
  assert(fabsf(sample().electrical_rad - HALL_PLL_TAU / 12.0f) < 0.00001f);
  float angle;
  assert(!HallPll_ElectricalAt(now, &angle));

  edge(25U, HALL_ENCODER_DIRECTION_FORWARD, false);
  assert(sample().mode == HALL_PLL_ACQUIRING);
  for (unsigned i = 0U; i < 6U; ++i)
    edge(25U, HALL_ENCODER_DIRECTION_FORWARD, true);

  HallPllDiagnostics s = sample();
  assert(s.mode == HALL_PLL_TRACKING && !s.absolute_zero_calibrated);
  assert(fabsf(s.electrical_rad_s - HALL_PLL_TAU * 84000000.0f / (6.0f * EDGE_PERIOD)) < 0.01f);
  assert(HallPll_ElectricalAt(hall.last_transition_tick, &angle));
  assert(fabsf(angle - config.forward_rad[hall.sector]) < 0.0001f);
  assert(HallPll_ElectricalAt(now + PERIOD, &angle));
  assert(!HallPll_ElectricalAt(now + 3U * PERIOD, &angle));
  assert(HallPll_MechanicalRelative(now, &angle));
  assert(fabsf(angle - 5.0f * HALL_PLL_TAU / 42.0f) < 0.0001f);

  /* A displaced edge changes the derivative, while the trajectory stays continuous. */
  HallPllDiagnostics before = sample();
  edge(24U, HALL_ENCODER_DIRECTION_FORWARD, true);
  s = sample();
  assert(s.mode == HALL_PLL_TRACKING);
  float predicted = before.electrical_rad + before.electrical_rad_s * 0.0024f;
  assert(fabsf(s.electrical_rad - predicted) < 0.0001f);
  assert(s.electrical_rad_s > before.electrical_rad_s);

  edge(10U, HALL_ENCODER_DIRECTION_REVERSE, false);
  assert(sample().mode == HALL_PLL_STALE && sample().code == HALL_PLL_REVERSED);
  for (unsigned i = 0U; i < 6U; ++i)
    edge(25U, HALL_ENCODER_DIRECTION_REVERSE, true);
  assert(sample().mode == HALL_PLL_STALE && sample().code == HALL_PLL_REVERSED);
  edge(10U, HALL_ENCODER_DIRECTION_FORWARD, false);
  for (unsigned i = 0U; i < 7U; ++i)
    edge(25U, HALL_ENCODER_DIRECTION_FORWARD, true);
  HallPllSnapshot output;
  HallPll_GetSnapshot(now, &output);
  assert(output.valid && output.electrical_rad_s > 0.0f);
  HallPll_GetSnapshot(sample().valid_until_tick, &output);
  assert(!output.valid);

  for (unsigned i = 0U; i < 40U; ++i) tick();
  assert(sample().mode == HALL_PLL_STALE && sample().code == HALL_PLL_EXPIRED);
  assert(!HallPll_ElectricalAt(now, &angle));

  hall.stopped = true;
  hall.previous_sector = HALL_ENCODER_SECTOR_UNKNOWN;
  ++hall.timeouts;
  tick();
  assert(sample().mode == HALL_PLL_SECTOR_ONLY);
  hall.sector = 3U;
  ++hall.invalid_transitions;
  tick();
  assert(sample().mode == HALL_PLL_SECTOR_ONLY);
  assert(fabsf(sample().electrical_rad - 7.0f * HALL_PLL_TAU / 12.0f) < 0.0001f);

  hall.valid_transitions += 2U;
  tick();
  assert(sample().code == HALL_PLL_EVENT_LOST);
  ++hall.overcaptures;
  tick();
  assert(sample().code == HALL_PLL_HALL_REJECTED);

  assert(HallPll_Update(&hall, now + 3U * PERIOD) == HALL_PLL_OK);
  assert(sample().code == HALL_PLL_DEADLINE);
  assert(HallPll_Update(NULL, now + 4U * PERIOD) == HALL_PLL_CLOCK_CHANGED);
  assert(sample().mode == HALL_PLL_FAULT);
  puts("Hall PLL host tests passed");
  return 0;
}
