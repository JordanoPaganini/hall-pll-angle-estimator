#ifndef ROTOR_MEASUREMENTS_H
#define ROTOR_MEASUREMENTS_H

#include "hall_encoder.h"

typedef enum
{
  ROTOR_MEASUREMENT_UNAVAILABLE = 0,
  ROTOR_MEASUREMENT_VALID,
  ROTOR_MEASUREMENT_STOPPED
} RotorMeasurementStatus;

/* Each function computes only the requested nonnegative magnitude. On an
 * unavailable or stopped measurement, *value is set to 0. */
RotorMeasurementStatus RotorMeasurements_ElectricalSpeedRadPerSec(
    const HallEncoderSnapshot *sample, float *value);
RotorMeasurementStatus RotorMeasurements_MechanicalSpeedRadPerSec(
    const HallEncoderSnapshot *sample, float *value);
RotorMeasurementStatus RotorMeasurements_MechanicalSpeedRpm(
    const HallEncoderSnapshot *sample, float *value);

#endif /* ROTOR_MEASUREMENTS_H */
