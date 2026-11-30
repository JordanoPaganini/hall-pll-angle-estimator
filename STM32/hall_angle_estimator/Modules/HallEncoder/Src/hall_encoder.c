#include "hall_encoder.h"

#include "stm32f4xx_hal.h"
#include <limits.h>

/* TIM2 flag masks are private to the peripheral path. */
#define HALL_ENCODER_CAPTURE_FLAGS (TIM_SR_CC1IF | TIM_SR_CC2IF | TIM_SR_CC3IF)
#define HALL_ENCODER_OVERCAPTURE_FLAGS (TIM_SR_CC1OF | TIM_SR_CC2OF | TIM_SR_CC3OF)
#define HALL_ENCODER_CAPTURE_INTERRUPTS (TIM_DIER_CC1IE | TIM_DIER_CC2IE | TIM_DIER_CC3IE)

static HallEncoderSnapshot work_state;
static volatile HallEncoderSnapshot published[2];
static volatile uint32_t published_index;
static volatile bool ready;
static uint8_t sector_by_state[8];
static uint8_t invert_mask;
static uint32_t stop_timeout_ticks;
static uint32_t reference_tick;
static bool have_reference;
#if HALL_ENCODER_PROFILE_ISR
static bool profile_enabled;
static volatile HallEncoderIsrStats isr_stats;
#endif

static bool HallEncoder_IsOneBit(uint8_t value)
{
  return value != 0U && (value & (uint8_t)(value - 1U)) == 0U;
}

static uint8_t HallEncoder_ReadState(void)
{
  return (uint8_t)((GPIOA->IDR ^ invert_mask) & HALL_ENCODER_STATE_MASK);
}

static bool HallEncoder_BuildSectorLookup(const HallEncoderConfig *config)
{
  for (uint32_t state = 0U; state < 8U; ++state)
  {
    sector_by_state[state] = HALL_ENCODER_SECTOR_UNKNOWN;
  }

  for (uint32_t sector = 0U; sector < HALL_ENCODER_SECTOR_COUNT; ++sector)
  {
    uint8_t state = config->forward_sequence[sector];
    if (state == 0U || state == 7U || state > 7U ||
        sector_by_state[state] != HALL_ENCODER_SECTOR_UNKNOWN)
    {
      return false;
    }
    sector_by_state[state] = (uint8_t)sector;
  }

  for (uint32_t sector = 0U; sector < HALL_ENCODER_SECTOR_COUNT; ++sector)
  {
    uint8_t current = config->forward_sequence[sector];
    uint8_t next = config->forward_sequence[(sector + 1U) % HALL_ENCODER_SECTOR_COUNT];
    if (!HallEncoder_IsOneBit((uint8_t)(current ^ next)))
    {
      return false;
    }
  }
  return true;
}

static uint32_t HallEncoder_GetCounterFrequencyHz(void)
{
  uint32_t pclk1_hz = HAL_RCC_GetPCLK1Freq();
  uint32_t timer_kernel_hz = pclk1_hz;

  /* PPRE1 encodings 0xx all mean DIV1; only 1xx divides APB1. */
  if ((RCC->CFGR & RCC_CFGR_PPRE1_2) != 0U)
  {
    if (pclk1_hz > UINT32_MAX / 2U)
    {
      return 0U;
    }
    timer_kernel_hz = pclk1_hz * 2U;
  }
  return timer_kernel_hz / (TIM2->PSC + 1U);
}

static void HallEncoder_Publish(void)
{
  uint32_t next = published_index ^ 1U;
  ++work_state.update_count;
  published[next] = work_state;
  __DMB();
  published_index = next;
}

static void HallEncoder_ArmStopCompare(uint32_t captured_tick)
{
  TIM2->DIER &= ~TIM_DIER_CC4IE;
  TIM2->CCR4 = captured_tick + stop_timeout_ticks;
  /* TIMx_SR is rc_w0: writing 0 clears only the selected flag. */
  TIM2->SR = ~TIM_SR_CC4IF;
  TIM2->DIER |= TIM_DIER_CC4IE;
}

static void HallEncoder_MarkStopped(void)
{
  if (work_state.stopped)
  {
    return;
  }
  TIM2->DIER &= ~TIM_DIER_CC4IE;
  work_state.stopped = true;
  work_state.interval_valid = false;
  work_state.interval_ticks = 0U;
  work_state.previous_sector = HALL_ENCODER_SECTOR_UNKNOWN;
  work_state.last_event_flags |= HALL_ENCODER_EVENT_TIMEOUT;
  ++work_state.timeouts;
  have_reference = false;
}

static void HallEncoder_ResynchronizeState(uint8_t hall_state)
{
  work_state.hall_state = hall_state;
  work_state.sector = sector_by_state[hall_state];
  work_state.sector_valid = work_state.sector != HALL_ENCODER_SECTOR_UNKNOWN;
  work_state.timestamp_valid = false;
  work_state.interval_valid = false;
  work_state.interval_ticks = 0U;
  work_state.previous_sector = HALL_ENCODER_SECTOR_UNKNOWN;
  have_reference = false;
}

static void HallEncoder_ProcessCapture(uint32_t tick, uint8_t channel_bit,
                                uint8_t hall_state)
{
  uint8_t new_sector = sector_by_state[hall_state];
  uint8_t old_sector = work_state.sector;
  uint8_t changed_bits = (uint8_t)(work_state.hall_state ^ hall_state);
  uint8_t next_old_sector;
  uint8_t next_new_sector;
  uint32_t elapsed = 0U;

  if (new_sector == HALL_ENCODER_SECTOR_UNKNOWN)
  {
    ++work_state.invalid_states;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_STATE;
    HallEncoder_ResynchronizeState(hall_state);
    return;
  }
  if (!work_state.sector_valid)
  {
    /* A valid level after 000/111 establishes a sector, not a speed sample. */
    HallEncoder_ResynchronizeState(hall_state);
    return;
  }
  if (changed_bits == 0U)
  {
    /* A rejected repeated level cannot move the timestamp reference. */
    ++work_state.invalid_transitions;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_TRANSITION;
    return;
  }
  if (changed_bits != channel_bit)
  {
    ++work_state.invalid_transitions;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_TRANSITION;
    HallEncoder_ResynchronizeState(hall_state);
    return;
  }

  next_old_sector = old_sector == HALL_ENCODER_SECTOR_COUNT - 1U ?
                    0U : (uint8_t)(old_sector + 1U);
  next_new_sector = new_sector == HALL_ENCODER_SECTOR_COUNT - 1U ?
                    0U : (uint8_t)(new_sector + 1U);
  if (new_sector != next_old_sector && old_sector != next_new_sector)
  {
    ++work_state.invalid_transitions;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_TRANSITION;
    HallEncoder_ResynchronizeState(hall_state);
    return;
  }

  if (have_reference)
  {
    elapsed = tick - reference_tick; /* Correct across one 32-bit wrap. */
    if (elapsed == 0U)
    {
      ++work_state.invalid_transitions;
      work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_TRANSITION;
      HallEncoder_ResynchronizeState(hall_state);
      return;
    }
    if (elapsed >= stop_timeout_ticks)
    {
      HallEncoder_MarkStopped();
    }
  }

  if (have_reference && new_sector == work_state.previous_sector)
  {
    ++work_state.reversals;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_DIRECTION_CHANGE;
    work_state.interval_valid = false;
  }
  else if (have_reference && !work_state.stopped)
  {
    work_state.interval_ticks = elapsed;
    work_state.interval_valid = true;
  }
  else
  {
    work_state.interval_valid = false;
  }

  if (!work_state.interval_valid)
  {
    work_state.interval_ticks = 0U;
  }
  work_state.hall_state = hall_state;
  work_state.sector = new_sector;
  work_state.sector_valid = true;
  work_state.previous_sector = old_sector;
  work_state.last_transition_tick = tick;
  work_state.timestamp_valid = true;
  work_state.stopped = false;
  ++work_state.valid_transitions;
  reference_tick = tick;
  have_reference = true;
  HallEncoder_ArmStopCompare(tick);
  /* If the deadline passed while the IRQ was being serviced, stop now. */
  if ((uint32_t)(TIM2->CNT - tick) >= stop_timeout_ticks)
  {
    HallEncoder_MarkStopped();
  }
}

static void HallEncoder_HandleAmbiguous(uint8_t hall_state, bool overcapture)
{
  ++work_state.ambiguous_captures;
  work_state.last_event_flags |= HALL_ENCODER_EVENT_AMBIGUOUS_CAPTURE;
  if (overcapture)
  {
    ++work_state.overcaptures;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_OVERCAPTURE;
  }
  if (sector_by_state[hall_state] == HALL_ENCODER_SECTOR_UNKNOWN)
  {
    ++work_state.invalid_states;
    work_state.last_event_flags |= HALL_ENCODER_EVENT_INVALID_STATE;
  }
  HallEncoder_ResynchronizeState(hall_state);
}

bool HallEncoder_Init(const HallEncoderConfig *config)
{
  uint32_t timer_hz;
  uint32_t timeout_ms;
  uint64_t timeout_ticks;
  uint8_t initial_state;

  if (ready || config == NULL || config->pole_pairs == 0U ||
      (config->invert_mask & (uint8_t)~HALL_ENCODER_STATE_MASK) != 0U ||
      !HallEncoder_BuildSectorLookup(config))
  {
    return false;
  }
  timer_hz = HallEncoder_GetCounterFrequencyHz();
  timeout_ms = config->stop_timeout_ms == 0U ?
               HALL_ENCODER_DEFAULT_STOP_TIMEOUT_MS : config->stop_timeout_ms;
  timeout_ticks = ((uint64_t)timer_hz * timeout_ms) / 1000U;
  if (timer_hz == 0U || timeout_ticks == 0U || timeout_ticks > INT32_MAX)
  {
    return false;
  }
  stop_timeout_ticks = (uint32_t)timeout_ticks;
  invert_mask = config->invert_mask;

  work_state = (HallEncoderSnapshot){0};
  work_state.timer_tick_hz = timer_hz;
  work_state.pole_pairs = config->pole_pairs;
  work_state.sector = HALL_ENCODER_SECTOR_UNKNOWN;
  work_state.previous_sector = HALL_ENCODER_SECTOR_UNKNOWN;
  work_state.stopped = true;
  initial_state = HallEncoder_ReadState();
  work_state.hall_state = initial_state;
  work_state.sector = sector_by_state[initial_state];
  work_state.sector_valid = work_state.sector != HALL_ENCODER_SECTOR_UNKNOWN;
  if (!work_state.sector_valid)
  {
    work_state.invalid_states = 1U;
    work_state.last_event_flags = HALL_ENCODER_EVENT_INVALID_STATE;
  }
  published[0] = work_state;
  published[1] = work_state;
  published_index = 0U;
  have_reference = false;

#if HALL_ENCODER_PROFILE_ISR
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  profile_enabled = (DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0U;
  isr_stats.min_cycles = UINT32_MAX;
#endif

  TIM2->DIER = 0U;
  TIM2->SR = 0U;
  TIM2->CNT = 0U;
  /* CH4 is an internal compare source; its output is not routed to a pin. */
  TIM2->CCER |= TIM_CCER_CC1E | TIM_CCER_CC2E | TIM_CCER_CC3E |
                TIM_CCER_CC4E;
  ready = true;
  TIM2->DIER = HALL_ENCODER_CAPTURE_INTERRUPTS;
  TIM2->CR1 |= TIM_CR1_CEN;
  return true;
}

void HallEncoder_TIM2_IRQHandler(void)
{
#if HALL_ENCODER_PROFILE_ISR
  uint32_t start_cycles = profile_enabled ? DWT->CYCCNT : 0U;
#endif
  uint32_t status = TIM2->SR;
  uint32_t pending = status & HALL_ENCODER_CAPTURE_FLAGS;
  uint32_t tick = 0U;
  uint8_t channel_bit = 0U;
  uint8_t pending_count = 0U;
  uint32_t late_status;
  uint32_t sampled_status;
  uint32_t overcapture;
  uint32_t clear_flags;

  /* Reading CCRx consumes CCxIF. Read before checking CCxOF as RM0090 advises. */
  if ((pending & TIM_SR_CC1IF) != 0U)
  {
    tick = TIM2->CCR1;
    channel_bit = 1U;
    ++pending_count;
  }
  if ((pending & TIM_SR_CC2IF) != 0U)
  {
    tick = TIM2->CCR2;
    channel_bit = 2U;
    ++pending_count;
  }
  if ((pending & TIM_SR_CC3IF) != 0U)
  {
    tick = TIM2->CCR3;
    channel_bit = 4U;
    ++pending_count;
  }
  late_status = TIM2->SR;
  overcapture = (status | late_status) & HALL_ENCODER_OVERCAPTURE_FLAGS;
  clear_flags = overcapture | (status & TIM_SR_CC4IF);
  if (clear_flags != 0U)
  {
    TIM2->SR = ~clear_flags;
  }

  if (ready && (pending_count != 0U || overcapture != 0U ||
                (status & TIM_SR_CC4IF) != 0U))
  {
    work_state.last_event_flags = HALL_ENCODER_EVENT_NONE;
    if (pending_count != 0U || overcapture != 0U)
    {
      uint8_t hall_state = HallEncoder_ReadState();
      sampled_status = TIM2->SR;
      if (pending_count != 1U || overcapture != 0U ||
          (sampled_status & HALL_ENCODER_CAPTURE_FLAGS) != 0U)
      {
        HallEncoder_HandleAmbiguous(hall_state, overcapture != 0U);
      }
      else
      {
        HallEncoder_ProcessCapture(tick, channel_bit, hall_state);
      }
    }
    if ((status & TIM_SR_CC4IF) != 0U && !work_state.stopped &&
        (uint32_t)(TIM2->CNT - reference_tick) >= stop_timeout_ticks)
    {
      HallEncoder_MarkStopped();
    }
    HallEncoder_Publish();
  }

#if HALL_ENCODER_PROFILE_ISR
  if (profile_enabled)
  {
    uint32_t cycles = DWT->CYCCNT - start_cycles;
    isr_stats.last_cycles = cycles;
    if (cycles < isr_stats.min_cycles)
    {
      isr_stats.min_cycles = cycles;
    }
    if (cycles > isr_stats.max_cycles)
    {
      isr_stats.max_cycles = cycles;
    }
    isr_stats.total_cycles += cycles;
    ++isr_stats.samples;
  }
#endif
}

bool HallEncoder_GetSnapshot(HallEncoderSnapshot *out)
{
  uint32_t primask;
  if (out == NULL || !ready)
  {
    return false;
  }
  primask = __get_PRIMASK();
  __disable_irq();
  *out = published[published_index];
  __set_PRIMASK(primask);
  return true;
}


#if HALL_ENCODER_PROFILE_ISR
bool HallEncoder_GetIsrStats(HallEncoderIsrStats *out)
{
  uint32_t primask;
  if (out == NULL || !profile_enabled)
  {
    return false;
  }
  primask = __get_PRIMASK();
  __disable_irq();
  *out = isr_stats;
  __set_PRIMASK(primask);
  return true;
}
#endif
