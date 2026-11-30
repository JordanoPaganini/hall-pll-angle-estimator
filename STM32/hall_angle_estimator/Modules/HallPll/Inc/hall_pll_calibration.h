#ifndef HALL_PLL_CALIBRATION_H
#define HALL_PLL_CALIBRATION_H

#include "hall_pll.h"

#ifndef HALL_PLL_ENABLE_CALIBRATION
#define HALL_PLL_ENABLE_CALIBRATION 0
#endif
#if HALL_PLL_ENABLE_CALIBRATION != 0 && HALL_PLL_ENABLE_CALIBRATION != 1
#error HALL_PLL_ENABLE_CALIBRATION must be 0 or 1
#endif

#if HALL_PLL_ENABLE_CALIBRATION
#define HALL_CAL_FORWARD 1U
#define HALL_CAL_REVERSE 2U
#define HALL_CAL_REQUIRED_TURNS 8U

typedef enum { HALL_CAL_IDLE, HALL_CAL_RUNNING, HALL_CAL_DONE, HALL_CAL_FAILED } HallCalState;

typedef struct {
  /* Both tables use increasing forward geometry and boundary 0 at zero. */
  float forward_rad[HALL_ENCODER_SECTOR_COUNT];
  float reverse_rad[HALL_ENCODER_SECTOR_COUNT];
  uint8_t available;
} HallCalCandidate;

typedef struct {
  HallCalState state;
  HallPllCode code;
  HallPllCode last_rejection;
  uint32_t rejected_windows;
  uint8_t requested, available, forward_turns, reverse_turns;
} HallCalProgress;

/* Explicit foreground calls. All timestamps are in the acquisition timer domain. */
HallPllCode HallCal_Start(uint8_t directions, uint32_t timeout_ticks,
                         const HallEncoderSnapshot *hall, uint32_t now);
void HallCal_Poll(const HallEncoderSnapshot *hall, uint32_t now);
void HallCal_GetProgress(HallCalProgress *out);
bool HallCal_GetCandidate(HallCalCandidate *out);
/* Updates a caller-owned config for a later PLL initialization. */
HallPllCode HallCal_PrepareConfig(const HallCalCandidate *candidate, HallPllConfig *config);
#endif

#endif
