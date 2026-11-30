#include "rotor_measurements.h"

#include <stddef.h>

#define ROTOR_PI_F 3.14159265358979323846f

static RotorMeasurementStatus RotorMeasurements_CheckSpeedInput(
    const HallEncoderSnapshot *sample, float *value)
{
  if (value == NULL)
  {
    return ROTOR_MEASUREMENT_UNAVAILABLE;
  }
  *value = 0.0f;

  if (sample == NULL)
  {
    return ROTOR_MEASUREMENT_UNAVAILABLE;
  }
  if (sample->stopped)
  {
    return ROTOR_MEASUREMENT_STOPPED;
  }
  if (!sample->interval_valid || sample->interval_ticks == 0U ||
      sample->timer_tick_hz == 0U || sample->pole_pairs == 0U)
  {
    return ROTOR_MEASUREMENT_UNAVAILABLE;
  }
  return ROTOR_MEASUREMENT_VALID;
}

RotorMeasurementStatus RotorMeasurements_ElectricalSpeedRadPerSec(
    const HallEncoderSnapshot *sample, float *value)
{
  RotorMeasurementStatus status = RotorMeasurements_CheckSpeedInput(sample, value);
  if (status == ROTOR_MEASUREMENT_VALID)
  {
    *value = (ROTOR_PI_F / 3.0f) *
             ((float)sample->timer_tick_hz / (float)sample->interval_ticks);
  }
  return status;
}

RotorMeasurementStatus RotorMeasurements_MechanicalSpeedRadPerSec(
    const HallEncoderSnapshot *sample, float *value)
{
  RotorMeasurementStatus status = RotorMeasurements_CheckSpeedInput(sample, value);
  if (status == ROTOR_MEASUREMENT_VALID)
  {
    *value = (ROTOR_PI_F / 3.0f) *
             ((float)sample->timer_tick_hz /
              ((float)sample->pole_pairs * (float)sample->interval_ticks));
  }
  return status;
}

RotorMeasurementStatus RotorMeasurements_MechanicalSpeedRpm(
    const HallEncoderSnapshot *sample, float *value)
{
  RotorMeasurementStatus status = RotorMeasurements_CheckSpeedInput(sample, value);
  if (status == ROTOR_MEASUREMENT_VALID)
  {
    *value = (10.0f * (float)sample->timer_tick_hz) /
             ((float)sample->pole_pairs * (float)sample->interval_ticks);
  }
  return status;
}
