#include "hall_pll.h"
#include "hall_pll_log.h"

#include <math.h>
#include <stdatomic.h>
#include <stddef.h>

#define PI (HALL_PLL_TAU * 0.5f)
#define LOCK_RAD (HALL_PLL_TAU / 72.0f)
#define HISTORY_SIZE 4U
#define DELIVERY_US 200U
#define LOCK_EDGES 6U

typedef struct {
  uint32_t tick;
  float phase;
  float frequency;
  float correction;
  float acceleration;
  float frequency_limit;
} Segment;

static struct {
  HallPllConfig config;
  HallPllDiagnostics state;
  Segment motion;
  Segment history[HISTORY_SIZE];
  uint32_t tick_hz, delivery, age_cap, last_count, last_rejects, last_reversal, last_timeout;
  float seconds_per_tick, natural;
  uint8_t head, count, coherent;
  bool saw_edge, active, initialized;
} pll;

static struct {
  struct { float electrical_rad, electrical_rad_s; uint32_t tick, lease; } slot[2];
  atomic_uint index;
} hall_pll_published;

static float minimum(float a, float b) { return a < b ? a : b; }
static float maximum(float a, float b) { return a > b ? a : b; }

static float wrap(float x)
{
  if (x >= HALL_PLL_TAU) return x - HALL_PLL_TAU;
  if (x < 0.0f) x += HALL_PLL_TAU;
  if (x >= HALL_PLL_TAU) return 0.0f;
  return x;
}

static float difference(float a, float b)
{
  float d = a - b;
  if (d > PI) d -= HALL_PLL_TAU;
  if (d < -PI) d += HALL_PLL_TAU;
  return d;
}

static uint8_t next(uint8_t sector) { return sector == 5U ? 0U : sector + 1U; }
static uint8_t previous(uint8_t sector) { return sector == 0U ? 5U : sector - 1U; }

static uint32_t rejections(const HallEncoderSnapshot *hall)
{
  return hall->invalid_states + hall->invalid_transitions +
         hall->ambiguous_captures + hall->overcaptures;
}

static void publish(HallPllMode mode, HallPllCode code)
{
#if HALL_PLL_LOG_LEVEL
  if (code != HALL_PLL_OK && pll.state.code != code) {
    PLL_LOG(mode == HALL_PLL_FAULT ? HALL_PLL_LOG_CRITICAL : HALL_PLL_LOG_WARNING,
            code, pll.state.tick, mode, "mode");
  }
  if (mode != pll.state.mode) {
    PLL_LOG(HALL_PLL_LOG_INFO1, 0x100U, pll.state.tick, mode, "mode");
  }
#endif
  pll.state.mode = mode;
  pll.state.code = code;
  unsigned slot = 1U ^ atomic_load_explicit(&hall_pll_published.index, memory_order_relaxed);
  hall_pll_published.slot[slot].electrical_rad = pll.state.electrical_rad;
  hall_pll_published.slot[slot].electrical_rad_s = pll.state.electrical_rad_s;
  hall_pll_published.slot[slot].tick = pll.state.tick;
  hall_pll_published.slot[slot].lease = mode == HALL_PLL_TRACKING ?
      pll.state.valid_until_tick - pll.state.tick : 0U;
  atomic_store_explicit(&hall_pll_published.index, slot, memory_order_release);
}

bool HallPll_ValidateForwardTable(const HallPllConfig *config, const float *edge)
{
  if (config == NULL || edge == NULL ||
      !(config->reject_rad >= LOCK_RAD && config->reject_rad < PI / 6.0f)) return false;
  float total = 0.0f;
  for (uint8_t i = 0; i < HALL_ENCODER_SECTOR_COUNT; ++i) {
    if (!(edge[i] >= 0.0f && edge[i] < HALL_PLL_TAU)) return false;
    float width = wrap(edge[next(i)] - edge[i]);
    if (!(width > 2.0f * config->reject_rad && width < PI)) return false;
    total += width;
  }
  return fabsf(total - HALL_PLL_TAU) < 0.001f;
}

static void set_sector(const HallEncoderSnapshot *hall)
{
  bool known = hall->sector_valid && hall->sector < HALL_ENCODER_SECTOR_COUNT;
  pll.state.sector = known ? hall->sector : HALL_ENCODER_SECTOR_UNKNOWN;
  pll.state.sector_half_width_rad = 0.0f;
  if (!known) return;

  uint8_t i = hall->sector;
  const float *f = pll.config.forward_rad;
  pll.state.sector_half_width_rad = 0.5f * wrap(f[next(i)] - f[i]);
}

static void reset_motion(bool show_sector)
{
  pll.active = false;
  pll.saw_edge = false;
  pll.count = 0U;
  pll.coherent = 0U;
  pll.natural = 0.0f;
  pll.state.electrical_rad_s = 0.0f;
  pll.state.valid_until_tick = pll.state.tick;
  if (show_sector && pll.state.sector < HALL_ENCODER_SECTOR_COUNT) {
    uint8_t i = pll.state.sector;
    float f = pll.config.forward_rad[i];
    pll.state.electrical_rad = wrap(f + pll.state.sector_half_width_rad);
  }
}

HallPllCode HallPll_Init(const HallPllConfig *config, const HallEncoderSnapshot *hall, uint32_t now)
{
  if (pll.initialized) return HALL_PLL_BAD_CONFIG;
  pll.state.tick = now;
  if (config == NULL || hall == NULL || hall->timer_tick_hz < 1000000U ||
      hall->timer_tick_hz > 200000000U || hall->pole_pairs == 0U ||
      !(config->max_electrical_rad_s > 0.0f && config->max_electrical_rad_s <= 2000.0f) ||
      config->max_prediction_ms == 0U || config->max_prediction_ms > 1000U ||
      !HallPll_ValidateForwardTable(config, config->forward_rad)) {
    publish(HALL_PLL_FAULT, HALL_PLL_BAD_CONFIG);
    return HALL_PLL_BAD_CONFIG;
  }
  pll.config = *config;
  pll.tick_hz = hall->timer_tick_hz;
  pll.seconds_per_tick = 1.0f / (float)pll.tick_hz;
  pll.delivery = (pll.tick_hz / 1000000U) * DELIVERY_US;
  pll.age_cap = (pll.tick_hz / 1000U) * config->max_prediction_ms;
  pll.state.pole_pairs = hall->pole_pairs;
  pll.state.absolute_zero_calibrated = config->absolute_zero_calibrated;
  pll.state.relative_sectors_calibrated = config->relative_sectors_calibrated;
  pll.last_count = hall->valid_transitions;
  pll.last_rejects = rejections(hall);
  pll.last_reversal = hall->reversals;
  pll.last_timeout = hall->timeouts;
  set_sector(hall);
  reset_motion(true);
  pll.initialized = true;
  publish(pll.state.sector == HALL_ENCODER_SECTOR_UNKNOWN ? HALL_PLL_INVALID :
          HALL_PLL_SECTOR_ONLY, HALL_PLL_OK);
  return HALL_PLL_OK;
}

/* Integrate until the frequency hits its directional bound, then coast there.
 * Correction was limited at adoption so the allowed interval includes the
 * starting frequency and the total derivative cannot reverse or overspeed. */
static float advance(const Segment *s, uint32_t ticks, float *frequency)
{
  float dt = (float)ticks * pll.seconds_per_tick;
  float change = s->acceleration * dt;
  *frequency = s->frequency + change;
  float ramp = dt;
  if ((change > 0.0f && *frequency > s->frequency_limit) ||
      (change < 0.0f && *frequency < s->frequency_limit)) {
    *frequency = s->frequency_limit;
    ramp = maximum(0.0f, minimum(dt, (*frequency - s->frequency) / s->acceleration));
  }
  return (*frequency + s->correction) * dt - 0.5f * (*frequency - s->frequency) * ramp;
}

static bool trajectory_at(uint32_t tick, float *rad)
{
  const Segment *s = &pll.motion;
  uint32_t dt = tick - s->tick;
  if (dt <= pll.delivery) {
    float frequency;
    *rad = wrap(s->phase + advance(s, dt, &frequency));
    return true;
  }
  for (uint8_t n = 0U; n < pll.count; ++n) {
    uint8_t slot = (pll.head + HISTORY_SIZE - 1U - n) % HISTORY_SIZE;
    s = &pll.history[slot];
    dt = tick - s->tick;
    if (dt <= pll.delivery) {
      float frequency;
      *rad = wrap(s->phase + advance(s, dt, &frequency));
      return true;
    }
  }
  return false;
}

static void move_to(uint32_t tick)
{
  Segment *s = &pll.motion;
  float frequency;
  float phase = s->phase + advance(s, tick - s->tick, &frequency);
  s->frequency = frequency;
  if (phase >= HALL_PLL_TAU) {
    if (++pll.state.relative_turn == pll.state.pole_pairs) pll.state.relative_turn = 0U;
  }
  s->phase = wrap(phase);
  s->tick = tick;
  pll.state.electrical_rad = s->phase;
  pll.state.electrical_rad_s = s->frequency + s->correction;
}

static bool set_lease(const HallEncoderSnapshot *hall, const float *edges, uint32_t now)
{
  uint8_t i = hall->sector;
  float width = wrap(edges[next(i)] - edges[i]);
  float speed = pll.state.electrical_rad_s;
  uint32_t cap = pll.age_cap;
  if (hall->interval_ticks <= cap / 3U) cap = 3U * hall->interval_ticks;
  if ((float)cap * pll.seconds_per_tick * speed > width + pll.config.reject_rad) {
    float seconds = (width + pll.config.reject_rad) / speed;
    cap = (uint32_t)(seconds * (float)pll.tick_hz);
  }
  pll.state.valid_until_tick = hall->last_transition_tick + cap;
  return now - hall->last_transition_tick < cap;
}

static HallPllCode accept_edge(const HallEncoderSnapshot *hall, uint32_t now)
{
  if (!hall->timestamp_valid || now - hall->last_transition_tick > pll.delivery) {
    return HALL_PLL_EDGE_LATE;
  }
  if (!pll.saw_edge || !hall->interval_valid) {
    pll.saw_edge = true;
    return HALL_PLL_OK;
  }
  if (hall->interval_ticks == 0U) return HALL_PLL_HALL_REJECTED;
  uint8_t boundary = hall->sector;
  const float *edges = pll.config.forward_rad;
  float reference = edges[boundary];
  float width = wrap(reference - edges[previous(boundary)]);
  float inverse_interval = (float)pll.tick_hz / (float)hall->interval_ticks;
  float measured = width * inverse_interval;
  if (measured > pll.config.max_electrical_rad_s) return HALL_PLL_SPEED;

  float residual = 0.0f;
  if (pll.active) {
    float at_edge;
    if (!trajectory_at(hall->last_transition_tick, &at_edge)) return HALL_PLL_EDGE_LATE;
    residual = difference(reference, at_edge);
    PLL_DETAIL(HALL_PLL_DETAIL_RESIDUAL, now, (int32_t)(residual * 1000.0f), "residual_mrad");
    if (fabsf(residual) > pll.config.reject_rad) return HALL_PLL_RESIDUAL;
    float speed = pll.state.electrical_rad_s;
    if (measured < 0.5f * speed || measured > 1.5f * speed) return HALL_PLL_SPEED;
  } else {
    float phase = wrap(reference + measured *
        ((float)(now - hall->last_transition_tick) * pll.seconds_per_tick));
    pll.motion = (Segment){.tick = now, .phase = phase,
        .frequency = measured};
    pll.state.electrical_rad = phase;
    pll.state.relative_origin_rad = phase;
    pll.state.relative_turn = 0U;
    pll.active = true;
  }

  float natural = minimum(HALL_PLL_TAU * 20.0f, 0.30f * inverse_interval);
  if (pll.natural > 0.0f) natural = minimum(natural, 1.2f * pll.natural);
  pll.natural = natural;
  float min_speed = 0.0f;
  float max_speed = pll.config.max_electrical_rad_s;
  float correction = 2.0f * natural * residual;
  pll.motion.correction = maximum(min_speed - pll.motion.frequency,
      minimum(max_speed - pll.motion.frequency, correction));
  pll.motion.acceleration = natural * natural * residual;
  pll.motion.frequency_limit = residual > 0.0f ?
      minimum(max_speed, max_speed - pll.motion.correction) :
      maximum(min_speed, min_speed - pll.motion.correction);
  pll.state.electrical_rad_s = pll.motion.frequency + pll.motion.correction;
  if (!set_lease(hall, edges, now)) return HALL_PLL_EXPIRED;

  if (fabsf(residual) <= LOCK_RAD && pll.state.electrical_rad_s > 0.0f) {
    if (pll.coherent < LOCK_EDGES) ++pll.coherent;
  } else {
    pll.coherent = 0U;
  }
  PLL_LOG(HALL_PLL_LOG_INFO1, 0x100U, now, (int32_t)(residual * 1000.0f), "phase_error_mrad");
  PLL_DETAIL(HALL_PLL_DETAIL_SPEED, now, (int32_t)(measured * 1000.0f), "edge_mrad_s");
  PLL_DETAIL(HALL_PLL_DETAIL_GAIN, now, (int32_t)(natural * 1000.0f), "natural_mrad_s");
  return HALL_PLL_OK;
}

HallPllCode HallPll_Update(const HallEncoderSnapshot *hall, uint32_t now)
{
  if (!pll.initialized) return HALL_PLL_BAD_CONFIG;
  if (pll.state.mode == HALL_PLL_FAULT) return pll.state.code;
  uint32_t step = now - pll.state.tick;
  pll.state.tick = now;

  if (hall == NULL || hall->timer_tick_hz != pll.tick_hz || hall->pole_pairs != pll.state.pole_pairs) {
    reset_motion(false);
    publish(HALL_PLL_FAULT, HALL_PLL_CLOCK_CHANGED);
    return HALL_PLL_CLOCK_CHANGED;
  }

  uint32_t edges = hall->valid_transitions - pll.last_count;
  uint32_t rejected = rejections(hall);
  bool bad_hall = rejected != pll.last_rejects;
  bool reversed = hall->reversals != pll.last_reversal;
  bool timed_out = hall->timeouts != pll.last_timeout;
  bool sector_changed = pll.state.sector != hall->sector;
  pll.last_count = hall->valid_transitions;
  pll.last_rejects = rejected;
  pll.last_reversal = hall->reversals;
  pll.last_timeout = hall->timeouts;
  if (edges || bad_hall || reversed || timed_out || sector_changed) set_sector(hall);

  HallPllCode code = HALL_PLL_OK;
  HallPllMode mode = HALL_PLL_ACQUIRING;
  if (step > pll.delivery) code = HALL_PLL_DEADLINE;
  else if (bad_hall) code = HALL_PLL_HALL_REJECTED;
  else if (edges > 1U) code = HALL_PLL_EVENT_LOST;
  else if (reversed || (edges == 1U && hall->sector_valid &&
           hall->previous_sector < HALL_ENCODER_SECTOR_COUNT &&
           next(hall->previous_sector) != hall->sector)) code = HALL_PLL_REVERSED;
  else if (timed_out && !hall->stopped) code = HALL_PLL_EXPIRED;

  if (pll.active && step <= pll.delivery) {
    pll.history[pll.head] = pll.motion;
    pll.head = (pll.head + 1U) % HISTORY_SIZE;
    if (pll.count < HISTORY_SIZE) ++pll.count;
    bool expires = (uint32_t)(pll.state.valid_until_tick - pll.motion.tick) <= step;
    uint32_t target = expires ? pll.state.valid_until_tick : now;
    move_to(target);
    if (expires && code == HALL_PLL_OK) code = HALL_PLL_EXPIRED;
    if (pll.state.electrical_rad_s == 0.0f && code == HALL_PLL_OK) code = HALL_PLL_SPEED;
  }

  if (code != HALL_PLL_OK || hall->stopped || pll.state.sector == HALL_ENCODER_SECTOR_UNKNOWN) {
    bool show_sector = hall->stopped && (sector_changed || pll.state.mode != HALL_PLL_SECTOR_ONLY);
    if (code != HALL_PLL_OK || show_sector || pll.active || pll.saw_edge) reset_motion(show_sector);
    mode = pll.state.sector == HALL_ENCODER_SECTOR_UNKNOWN ? HALL_PLL_INVALID :
        hall->stopped ? HALL_PLL_SECTOR_ONLY : HALL_PLL_STALE;
  } else {
    if (edges == 1U) {
      code = accept_edge(hall, now);
      if (code != HALL_PLL_OK) reset_motion(false);
    }
    if (pll.coherent >= LOCK_EDGES) mode = HALL_PLL_TRACKING;
    else if (code != HALL_PLL_OK || (edges == 0U && pll.state.mode == HALL_PLL_STALE)) {
      mode = HALL_PLL_STALE;
      if (code == HALL_PLL_OK) code = pll.state.code;
    }
  }
  publish(mode, code);
  return HALL_PLL_OK;
}

void HallPll_GetSnapshot(uint32_t now, HallPllSnapshot *out)
{
  if (out != NULL) {
    unsigned slot = atomic_load_explicit(&hall_pll_published.index, memory_order_acquire);
    out->electrical_rad = hall_pll_published.slot[slot].electrical_rad;
    out->electrical_rad_s = hall_pll_published.slot[slot].electrical_rad_s;
    out->valid = now - hall_pll_published.slot[slot].tick < hall_pll_published.slot[slot].lease;
  }
}

void HallPll_GetDiagnostics(HallPllDiagnostics *out)
{
  if (out != NULL) *out = pll.state;
}

bool HallPll_ElectricalAt(uint32_t tick, float *rad)
{
  if (rad == NULL || pll.state.mode != HALL_PLL_TRACKING) return false;
  uint32_t delta = tick - pll.state.tick;
  if (delta <= pll.delivery) {
    if (delta >= (uint32_t)(pll.state.valid_until_tick - pll.state.tick)) return false;
  } else if ((uint32_t)(pll.state.tick - tick) > pll.delivery) {
    return false;
  }
  return trajectory_at(tick, rad);
}

bool HallPll_MechanicalRelative(uint32_t now, float *rad)
{
  const HallPllDiagnostics *snapshot = &pll.state;
  if (rad == NULL || snapshot->mode != HALL_PLL_TRACKING ||
      now - snapshot->tick >= snapshot->valid_until_tick - snapshot->tick) return false;
  float electrical = (float)snapshot->relative_turn * HALL_PLL_TAU +
      snapshot->electrical_rad - snapshot->relative_origin_rad;
  *rad = wrap(electrical / (float)snapshot->pole_pairs);
  return true;
}
