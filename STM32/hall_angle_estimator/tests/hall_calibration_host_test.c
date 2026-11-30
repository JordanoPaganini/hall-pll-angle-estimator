#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hall_pll_calibration.h"

static uint32_t now = UINT32_MAX - 250U;
static HallEncoderSnapshot hall = {
  .timer_tick_hz = 84000000U, .sector_valid = true, .stopped = true,
  .previous_sector = HALL_ENCODER_SECTOR_UNKNOWN
};

static void edge(bool forward, uint32_t ticks, bool interval_valid)
{
  hall.previous_sector = hall.sector;
  hall.sector = (hall.sector + (forward ? 1U : 5U)) % HALL_ENCODER_SECTOR_COUNT;
  hall.last_transition_tick = now += ticks;
  hall.interval_ticks = ticks;
  hall.timestamp_valid = true;
  hall.interval_valid = interval_valid;
  hall.stopped = false;
  ++hall.valid_transitions;
  HallCal_Poll(&hall, now);
}

static void turn(bool forward, const uint32_t *widths, unsigned scale)
{
  for (unsigned i = 0; i < HALL_ENCODER_SECTOR_COUNT; ++i)
    edge(forward, widths[hall.sector] * scale, true);
}

static HallCalProgress progress(void)
{
  HallCalProgress p;
  HallCal_GetProgress(&p);
  return p;
}

int main(void)
{
  const uint32_t forward[] = {90, 100, 105, 95, 110, 100};
  const uint32_t reverse[] = {100, 95, 90, 115, 105, 95};
  const uint32_t distorted[] = {95, 95, 105, 95, 110, 100};
  assert(HallCal_Start(0U, 1000000U, &hall, now) == HALL_PLL_CAL_REQUEST);
  assert(HallCal_Start(HALL_CAL_FORWARD | HALL_CAL_REVERSE, 1000000U, &hall, now) == HALL_PLL_OK);
  assert(HallCal_Start(HALL_CAL_FORWARD, 1000000U, &hall, now) == HALL_PLL_CAL_REQUEST);
  edge(true, 100U, false);
  turn(true, forward, 1U);
  turn(true, distorted, 1U);
  assert(progress().last_rejection == HALL_PLL_CAL_UNSTABLE && progress().forward_turns == 0U);

  edge(true, 100U, true);
  turn(true, forward, 1U);
  turn(true, forward, 2U);
  assert(progress().last_rejection == HALL_PLL_CAL_UNSTABLE && progress().rejected_windows == 2U);

  edge(true, 100U, true);
  for (unsigned i = 0; i < HALL_CAL_REQUIRED_TURNS; ++i) turn(true, forward, 1U);
  HallCalCandidate c;
  assert(progress().available == HALL_CAL_FORWARD && !HallCal_GetCandidate(&c));
  edge(false, 100U, false);
  for (unsigned i = 0; i < HALL_CAL_REQUIRED_TURNS; ++i) turn(false, reverse, 1U);

  assert(progress().state == HALL_CAL_DONE && HallCal_GetCandidate(&c));
  assert(c.available == (HALL_CAL_FORWARD | HALL_CAL_REVERSE));
  assert(c.forward_rad[0] == 0.0f && c.reverse_rad[0] == 0.0f);
  uint32_t f = 0U, r = 0U;
  for (unsigned i = 1U; i < HALL_ENCODER_SECTOR_COUNT; ++i) {
    f += forward[i - 1U];
    r += reverse[i - 1U];
    assert(fabsf(c.forward_rad[i] - HALL_PLL_TAU * (float)f / 600.0f) < 0.00001f);
    assert(fabsf(c.reverse_rad[i] - HALL_PLL_TAU * (float)r / 600.0f) < 0.00001f);
  }

  HallPllConfig config = {.reject_rad = 0.49f, .absolute_zero_calibrated = true};
  assert(HallCal_PrepareConfig(&c, &config) == HALL_PLL_CAL_TABLE);
  assert(config.absolute_zero_calibrated && !config.relative_sectors_calibrated && config.forward_rad[1] == 0.0f);
  config.reject_rad = 0.4f;
  assert(HallCal_PrepareConfig(&c, &config) == HALL_PLL_OK);
  assert(!config.absolute_zero_calibrated && config.relative_sectors_calibrated);
  assert(memcmp(config.forward_rad, c.forward_rad, sizeof config.forward_rad) == 0);

  assert(HallCal_Start(HALL_CAL_FORWARD, 1000U, &hall, now) == HALL_PLL_OK);
  hall.valid_transitions += 2U;
  HallCal_Poll(&hall, now + 100U);
  assert(progress().last_rejection == HALL_PLL_CAL_CAPTURE);
  HallCal_Poll(&hall, now + 1000U);
  assert(progress().state == HALL_CAL_FAILED && progress().code == HALL_PLL_CAL_TIMEOUT);
  assert(!HallCal_GetCandidate(&c));
  puts("Hall calibration host tests passed");
  return 0;
}
