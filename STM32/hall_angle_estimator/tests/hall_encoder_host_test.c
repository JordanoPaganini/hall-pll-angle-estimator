#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "rotor_measurements.h"
#include "stm32f4xx_hal.h"

TIM_TypeDef hall_test_tim2;
GPIO_TypeDef hall_test_gpioa;
RCC_TypeDef hall_test_rcc;
CoreDebug_Type hall_test_core_debug;
DWT_Type hall_test_dwt;
uint32_t hall_test_pclk1_hz;

/* Test the private transition logic without adding hooks to the firmware API. */
#include "../Modules/HallEncoder/Src/hall_encoder.c"

static HallEncoderSnapshot capture(uint32_t tick, uint8_t channel_bit, uint8_t state)
{
  HallEncoderSnapshot sample;
  hall_test_tim2.CNT = tick;
  work_state.last_event_flags = HALL_ENCODER_EVENT_NONE;
  HallEncoder_ProcessCapture(tick, channel_bit, state);
  HallEncoder_Publish();
  assert(HallEncoder_GetSnapshot(&sample));
  return sample;
}

static void check_close(float actual, float expected, float tolerance)
{
  assert(fabsf(actual - expected) < tolerance);
}

int main(void)
{
  HallEncoderConfig config = {
    .pole_pairs = 7U,
    .forward_sequence = {1U, 5U, 4U, 6U, 2U, 3U}
  };
  HallEncoderSnapshot sample;
  RotorMeasurementStatus status;
  float value;

  hall_test_pclk1_hz = 42000000U;
  hall_test_rcc.CFGR = RCC_CFGR_PPRE1;
  hall_test_gpioa.IDR = 1U;

  assert(HallEncoder_GetCounterFrequencyHz() == 84000000U);
  hall_test_rcc.CFGR = 0U;
  assert(HallEncoder_GetCounterFrequencyHz() == 42000000U);
  hall_test_rcc.CFGR = 1U << 10; /* PPRE1=001 still means HCLK/1. */
  assert(HallEncoder_GetCounterFrequencyHz() == 42000000U);
  hall_test_tim2.PSC = 1U;
  assert(HallEncoder_GetCounterFrequencyHz() == 21000000U);
  hall_test_tim2.PSC = 0U;
  hall_test_rcc.CFGR = RCC_CFGR_PPRE1;

  config.forward_sequence[1] = 1U;
  assert(!HallEncoder_Init(&config));
  config.forward_sequence[1] = 5U;
  assert(HallEncoder_Init(&config));
  assert(!HallEncoder_Init(&config));
  assert(stop_timeout_ticks == 84000000U);
#if HALL_ENCODER_PROFILE_ISR
  assert((hall_test_dwt.CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0U);
#else
  assert(hall_test_dwt.CTRL == 0U && hall_test_core_debug.DEMCR == 0U);
#endif
  assert(HallEncoder_GetSnapshot(&sample));
  assert(!HallEncoder_GetSnapshot(0));
  assert(sample.stopped && sample.sector_valid && sample.sector == 0U);
  assert(!sample.timestamp_valid && !sample.interval_valid);
  assert(sample.timer_tick_hz == 84000000U);
  assert((hall_test_tim2.CCER & TIM_CCER_CC4E) != 0U);

  sample = capture(1000U, 4U, 5U);
  assert(sample.sector == 1U && HallEncoder_GetDirection(&sample) == HALL_ENCODER_DIRECTION_FORWARD);
  assert(sample.valid_transitions == 1U && !sample.interval_valid);
  sample = capture(241000U, 1U, 4U);
  assert(sample.sector == 2U && sample.interval_valid);
  assert(sample.interval_ticks == 240000U);
  status = RotorMeasurements_ElectricalSpeedRadPerSec(&sample, &value);
  assert(status == ROTOR_MEASUREMENT_VALID);
  check_close(value, 366.519135f, 0.001f);
  status = RotorMeasurements_MechanicalSpeedRadPerSec(&sample, &value);
  assert(status == ROTOR_MEASUREMENT_VALID);
  check_close(value, 52.359879f, 0.001f);
  status = RotorMeasurements_MechanicalSpeedRpm(&sample, &value);
  assert(status == ROTOR_MEASUREMENT_VALID);
  check_close(value, 500.0f, 0.001f);

  sample = capture(481000U, 1U, 5U);
  assert(HallEncoder_GetDirection(&sample) == HALL_ENCODER_DIRECTION_REVERSE);
  assert(sample.reversals == 1U && !sample.interval_valid);
  assert((sample.last_event_flags & HALL_ENCODER_EVENT_DIRECTION_CHANGE) != 0U);
  sample = capture(721000U, 4U, 1U);
  assert(HallEncoder_GetDirection(&sample) == HALL_ENCODER_DIRECTION_REVERSE && sample.interval_valid);
  assert(RotorMeasurements_MechanicalSpeedRpm(&sample, &value) == ROTOR_MEASUREMENT_VALID);
  check_close(value, 500.0f, 0.001f);

  sample = capture(722000U, 1U, 1U);
  assert(sample.invalid_transitions == 1U && sample.interval_valid);
  assert(sample.last_transition_tick == 721000U);

  sample = capture(800000U, 1U, 0U);
  assert(!sample.sector_valid && !sample.interval_valid);
  assert(!sample.timestamp_valid);
  assert(sample.invalid_states == 1U);
  sample = capture(900000U, 1U, 1U);
  assert(sample.sector_valid && !sample.interval_valid);
  sample = capture(1000000U, 4U, 5U);
  assert(!sample.interval_valid);
  sample = capture(1240000U, 1U, 4U);
  assert(sample.interval_valid && sample.interval_ticks == 240000U);

  work_state.last_event_flags = HALL_ENCODER_EVENT_NONE;
  HallEncoder_MarkStopped();
  HallEncoder_Publish();
  assert(HallEncoder_GetSnapshot(&sample));
  assert(sample.stopped && !sample.interval_valid && sample.timeouts == 1U);
  assert(RotorMeasurements_MechanicalSpeedRpm(&sample, &value) == ROTOR_MEASUREMENT_STOPPED);
  assert(value == 0.0f);
  sample = capture(85000000U, 2U, 6U);
  assert(!sample.stopped && !sample.interval_valid);
  sample = capture(85240000U, 4U, 2U);
  assert(sample.interval_valid && sample.interval_ticks == 240000U);
  sample = capture(85540000U, 1U, 3U);
  assert(sample.interval_valid && sample.interval_ticks == 300000U);
  assert(RotorMeasurements_MechanicalSpeedRpm(&sample, &value) == ROTOR_MEASUREMENT_VALID);
  check_close(value, 400.0f, 0.001f);
  sample = capture(85780000U, 2U, 1U);
  assert(sample.interval_valid && sample.interval_ticks == 240000U);
  assert(RotorMeasurements_MechanicalSpeedRpm(&sample, &value) == ROTOR_MEASUREMENT_VALID);
  check_close(value, 500.0f, 0.001f);

  reference_tick = 0xFFFFFF00U;
  have_reference = true;
  work_state.hall_state = 2U;
  work_state.sector = 4U;
  work_state.sector_valid = true;
  work_state.previous_sector = 3U;
  work_state.stopped = false;
  sample = capture(0x000002E8U, 1U, 3U);
  assert(sample.interval_valid && sample.interval_ticks == 1000U);
  assert(sample.sector == 5U);

  sample = capture(0x00000400U, 1U, 4U);
  assert(sample.invalid_transitions == 2U && !sample.interval_valid);
  assert(!sample.timestamp_valid);
  sample = capture(0x00000500U, 1U, 7U);
  assert(sample.invalid_states == 2U && !sample.sector_valid);

  /* Timeout remains active even when a rejected edge invalidates timestamp. */
  hall_test_tim2.CNT = reference_tick + stop_timeout_ticks;
  hall_test_tim2.SR = TIM_SR_CC4IF;
  HallEncoder_TIM2_IRQHandler();
  assert(HallEncoder_GetSnapshot(&sample));
  assert(sample.stopped && !sample.interval_valid);
  assert((sample.last_event_flags & HALL_ENCODER_EVENT_TIMEOUT) != 0U);

  work_state.last_event_flags = HALL_ENCODER_EVENT_NONE;
  HallEncoder_HandleAmbiguous(0U, true);
  HallEncoder_Publish();
  assert(HallEncoder_GetSnapshot(&sample));
  assert(sample.ambiguous_captures == 1U && sample.overcaptures == 1U);
  assert(sample.invalid_states == 3U && !sample.sector_valid);
  assert((sample.last_event_flags & HALL_ENCODER_EVENT_OVERCAPTURE) != 0U);

  assert(RotorMeasurements_MechanicalSpeedRpm(0, &value) == ROTOR_MEASUREMENT_UNAVAILABLE);
  assert(value == 0.0f);
  assert(RotorMeasurements_MechanicalSpeedRpm(&sample, 0) == ROTOR_MEASUREMENT_UNAVAILABLE);

  ready = false;
  config.invert_mask = 4U;
  config.stop_timeout_ms = 1500U;
  hall_test_gpioa.IDR = 5U;
  assert(HallEncoder_Init(&config));
  assert(stop_timeout_ticks == 126000000U);
  assert(HallEncoder_GetSnapshot(&sample));
  assert(sample.hall_state == 1U && sample.sector == 0U);
  hall_test_gpioa.IDR = 1U;
  assert(HallEncoder_ReadState() == 5U);
#if HALL_ENCODER_PROFILE_ISR
  HallEncoderIsrStats stats;
  assert(HallEncoder_GetIsrStats(&stats));
  assert(stats.samples >= 1U);
#endif
  puts("hall_encoder_host_test: PASS");
  return 0;
}
