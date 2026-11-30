#ifndef HALL_PLL_H
#define HALL_PLL_H

#include "hall_encoder.h"

#define HALL_PLL_RATE_HZ 10000U
#define HALL_PLL_TAU 6.2831853071795864769f

typedef enum {
  HALL_PLL_INVALID, HALL_PLL_SECTOR_ONLY, HALL_PLL_ACQUIRING,
  HALL_PLL_TRACKING, HALL_PLL_STALE, HALL_PLL_FAULT
} HallPllMode;

typedef enum {
  HALL_PLL_OK = 0,
  HALL_PLL_BAD_CONFIG = 0x111,
  HALL_PLL_HALL_INIT = 0x112,
  HALL_PLL_SCHEDULER_INIT = 0x113,
  HALL_PLL_HALL_REJECTED = 0x121,
  HALL_PLL_EVENT_LOST = 0x122,
  HALL_PLL_EDGE_LATE = 0x123,
  HALL_PLL_REVERSED = 0x124,
  HALL_PLL_RESIDUAL = 0x131,
  HALL_PLL_SPEED = 0x132,
  HALL_PLL_EXPIRED = 0x133,
  HALL_PLL_DEADLINE = 0x141,
  HALL_PLL_CLOCK_CHANGED = 0x142,
  HALL_PLL_LOG_MASK = 0x151,
  HALL_PLL_CAL_REQUEST = 0x161,
  HALL_PLL_CAL_CAPTURE = 0x162,
  HALL_PLL_CAL_UNSTABLE = 0x163,
  HALL_PLL_CAL_TIMEOUT = 0x164,
  HALL_PLL_CAL_TABLE = 0x165
} HallPllCode;

typedef struct {
  /* Index is the sector entered in the configured forward sequence. */
  float forward_rad[HALL_ENCODER_SECTOR_COUNT];
  float max_electrical_rad_s;
  float reject_rad;
  uint16_t max_prediction_ms;
  bool relative_sectors_calibrated;
  bool absolute_zero_calibrated;
} HallPllConfig;

typedef struct {
  float electrical_rad;
  float electrical_rad_s;
  bool valid;
} HallPllSnapshot;

typedef struct {
  uint32_t tick;
  uint32_t valid_until_tick;
  float electrical_rad;
  float electrical_rad_s; /* Magnitude. */
  float sector_half_width_rad;
  HallPllMode mode;
  HallPllCode code;
  uint8_t sector;
  uint8_t pole_pairs;
  uint8_t relative_turn;
  float relative_origin_rad;
  bool relative_sectors_calibrated;
  bool absolute_zero_calibrated;
} HallPllDiagnostics;

/* Single writer. Init once, then Update at 10 kHz with the same Hall clock. */
HallPllCode HallPll_Init(const HallPllConfig *config, const HallEncoderSnapshot *hall,
                        uint32_t now);
/* Returns a fatal code only when periodic processing must stop. */
HallPllCode HallPll_Update(const HallEncoderSnapshot *hall, uint32_t now);

/* Coherent in foreground or an ordinary interrupt that can preempt the writer. */
void HallPll_GetSnapshot(uint32_t now, HallPllSnapshot *out);
/* Foreground only. Detailed state is copied only on request. */
void HallPll_GetDiagnostics(HallPllDiagnostics *out);
bool HallPll_ValidateForwardTable(const HallPllConfig *config, const float *edge);
/* Foreground only, with the same single-writer ownership as Update. */
bool HallPll_ElectricalAt(uint32_t tick, float *rad);
/* Relative to the current acquisition. Requires a fresh tracking snapshot. */
bool HallPll_MechanicalRelative(uint32_t now, float *rad);

#endif
