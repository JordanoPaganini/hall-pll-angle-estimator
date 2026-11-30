#include "hall_pll_calibration.h"

#if HALL_PLL_ENABLE_CALIBRATION
#include "hall_pll_log.h"
#include <stddef.h>
#include <string.h>

#define SECTORS HALL_ENCODER_SECTOR_COUNT
#define PERIOD_SPREAD 0.02f
#define FRACTION_SPREAD (1.0f / 360.0f)

static struct {
  HallCalProgress progress;
  HallCalCandidate candidate;
  uint32_t start, timeout, clock, edge_tick, count, rejects, stops;
  uint32_t durations[SECTORS];
  float low[SECTORS], high[SECTORS], sum[SECTORS];
  float period_low, period_high;
  uint8_t sector, edges, side, turns;
} cal;

static uint32_t rejected(const HallEncoderSnapshot *hall)
{
  return hall->invalid_states + hall->invalid_transitions +
         hall->ambiguous_captures + hall->overcaptures;
}

static void reset_window(void)
{
  cal.edges = 0U;
  cal.turns = 0U;
  cal.side = 0U;
  cal.progress.forward_turns = (cal.candidate.available & HALL_CAL_FORWARD) ? HALL_CAL_REQUIRED_TURNS : 0U;
  cal.progress.reverse_turns = (cal.candidate.available & HALL_CAL_REVERSE) ? HALL_CAL_REQUIRED_TURNS : 0U;
}

static void reject_window(HallPllCode code, uint32_t now)
{
  (void)now;
  ++cal.progress.rejected_windows;
  cal.progress.last_rejection = code;
  PLL_LOG(HALL_PLL_LOG_WARNING, code, now, (int32_t)cal.side, "cal_rejected_side");
  reset_window();
}

static void fail(HallPllCode code, uint32_t now)
{
  (void)now;
  cal.progress.state = HALL_CAL_FAILED;
  cal.progress.code = code;
  PLL_LOG(HALL_PLL_LOG_WARNING, code, now, (int32_t)cal.progress.last_rejection, "cal_failed_after");
}

HallPllCode HallCal_Start(uint8_t directions, uint32_t timeout_ticks,
                         const HallEncoderSnapshot *hall, uint32_t now)
{
  if (cal.progress.state == HALL_CAL_RUNNING || hall == NULL || hall->timer_tick_hz == 0U ||
      directions == 0U || directions > (HALL_CAL_FORWARD | HALL_CAL_REVERSE) ||
      timeout_ticks == 0U || timeout_ticks > INT32_MAX) {
    PLL_LOG(HALL_PLL_LOG_WARNING, HALL_PLL_CAL_REQUEST, now, directions, "cal_request");
    return HALL_PLL_CAL_REQUEST;
  }
  memset(&cal, 0, sizeof cal);
  cal.start = now;
  cal.timeout = timeout_ticks;
  cal.clock = hall->timer_tick_hz;
  cal.count = hall->valid_transitions;
  cal.rejects = rejected(hall);
  cal.stops = hall->timeouts;
  cal.progress.state = HALL_CAL_RUNNING;
  cal.progress.requested = directions;
  PLL_LOG(HALL_PLL_LOG_INFO1, 0x100U, now, directions, "cal_started");
  return HALL_PLL_OK;
}

static void start_turn(const HallEncoderSnapshot *hall, uint8_t side)
{
  cal.side = side;
  cal.sector = hall->sector;
  cal.edge_tick = hall->last_transition_tick;
  cal.edges = 0U;
}

static void finish_turn(uint32_t now)
{
  uint32_t total = 0U;
  for (unsigned i = 0; i < SECTORS; ++i) total += cal.durations[i];
  /* Every interval was within the same bounded session, so the sum cannot wrap. */
  float inverse = 1.0f / (float)total;
  float period = (float)total;
  float lo = cal.turns && cal.period_low < period ? cal.period_low : period;
  float hi = cal.turns && cal.period_high > period ? cal.period_high : period;
  if (hi - lo > PERIOD_SPREAD * lo) {
    reject_window(HALL_PLL_CAL_UNSTABLE, now);
    return;
  }
  cal.period_low = lo;
  cal.period_high = hi;
  for (unsigned i = 0; i < SECTORS; ++i) {
    float fraction = (float)cal.durations[i] * inverse;
    float low = cal.turns && cal.low[i] < fraction ? cal.low[i] : fraction;
    float high = cal.turns && cal.high[i] > fraction ? cal.high[i] : fraction;
    if (high - low > FRACTION_SPREAD) {
      reject_window(HALL_PLL_CAL_UNSTABLE, now);
      return;
    }
    cal.low[i] = low;
    cal.high[i] = high;
    cal.sum[i] = cal.turns ? cal.sum[i] + fraction : fraction;
  }

  ++cal.turns;
  if (cal.side == HALL_CAL_FORWARD) cal.progress.forward_turns = cal.turns;
  else cal.progress.reverse_turns = cal.turns;

  if (cal.turns != HALL_CAL_REQUIRED_TURNS) return;
  float *table = cal.side == HALL_CAL_FORWARD ? cal.candidate.forward_rad : cal.candidate.reverse_rad;
  table[0] = 0.0f;
  for (unsigned i = 1; i < SECTORS; ++i)
    table[i] = table[i - 1U] + cal.sum[i - 1U] * (HALL_PLL_TAU / HALL_CAL_REQUIRED_TURNS);
  cal.candidate.available |= cal.side;
  cal.progress.available = cal.candidate.available;
  PLL_LOG(HALL_PLL_LOG_INFO1, 0x100U, now, cal.side, "cal_table_ready");
  reset_window();
  if (cal.progress.available == cal.progress.requested) cal.progress.state = HALL_CAL_DONE;
}

void HallCal_Poll(const HallEncoderSnapshot *hall, uint32_t now)
{
  if (cal.progress.state != HALL_CAL_RUNNING) return;
  if (now - cal.start >= cal.timeout) {
    fail(HALL_PLL_CAL_TIMEOUT, now);
    return;
  }
  if (hall == NULL || hall->timer_tick_hz != cal.clock) {
    fail(HALL_PLL_CAL_CAPTURE, now);
    return;
  }
  const uint32_t edges = hall->valid_transitions - cal.count;
  const uint32_t rejects = rejected(hall);
  bool discontinuity = edges > 1U || rejects != cal.rejects || hall->timeouts != cal.stops;
  cal.count = hall->valid_transitions;
  cal.rejects = rejects;
  cal.stops = hall->timeouts;
  if (discontinuity) {
    reject_window(HALL_PLL_CAL_CAPTURE, now);
    return;
  }
  if (edges == 0U) return;

  const HallEncoderDirection direction = HallEncoder_GetDirection(hall);
  uint8_t side = direction == HALL_ENCODER_DIRECTION_FORWARD ? HALL_CAL_FORWARD :
                 direction == HALL_ENCODER_DIRECTION_REVERSE ? HALL_CAL_REVERSE : 0U;
  uint32_t age = hall->last_transition_tick - cal.start;
  if (side == 0U || age > now - cal.start) {
    reject_window(HALL_PLL_CAL_CAPTURE, now);
    return;
  }
  if (cal.side != 0U && cal.side != side) reject_window(HALL_PLL_CAL_CAPTURE, now);
  if ((side & (cal.progress.requested & ~cal.candidate.available)) == 0U) return;
  if (cal.side == 0U) {
    start_turn(hall, side);
    return;
  }

  uint32_t duration = hall->last_transition_tick - cal.edge_tick;
  if (hall->previous_sector != cal.sector || !hall->interval_valid ||
      duration == 0U || duration != hall->interval_ticks) {
    reject_window(HALL_PLL_CAL_CAPTURE, now);
    start_turn(hall, side);
    return;
  }
  cal.durations[cal.sector] = duration;
  cal.sector = hall->sector;
  cal.edge_tick = hall->last_transition_tick;
  if (++cal.edges == SECTORS) {
    cal.edges = 0U;
    finish_turn(now);
  }
}

void HallCal_GetProgress(HallCalProgress *out)
{
  if (out != NULL) *out = cal.progress;
}

bool HallCal_GetCandidate(HallCalCandidate *out)
{
  if (out == NULL || cal.progress.state != HALL_CAL_DONE) return false;
  *out = cal.candidate;
  return true;
}

HallPllCode HallCal_PrepareConfig(const HallCalCandidate *candidate, HallPllConfig *config)
{
  if (candidate == NULL || config == NULL || (candidate->available & HALL_CAL_FORWARD) == 0U ||
      candidate->forward_rad[0] != 0.0f ||
      !HallPll_ValidateForwardTable(config, candidate->forward_rad)) {
    PLL_LOG(HALL_PLL_LOG_WARNING, HALL_PLL_CAL_TABLE, 0U, 0, "cal_table_invalid");
    return HALL_PLL_CAL_TABLE;
  }
  memcpy(config->forward_rad, candidate->forward_rad, sizeof config->forward_rad);
  config->relative_sectors_calibrated = true;
  config->absolute_zero_calibrated = false;
  return HALL_PLL_OK;
}
#endif
