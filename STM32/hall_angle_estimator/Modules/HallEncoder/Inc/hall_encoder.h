#ifndef HALL_ENCODER_H
#define HALL_ENCODER_H

#include <stdbool.h>
#include <stdint.h>

/* H1 is bit 0 (PA0), H2 is bit 1 (PA1), H3 is bit 2 (PA2). */
#define HALL_ENCODER_SECTOR_COUNT 6U
#define HALL_ENCODER_SECTOR_UNKNOWN 0xFFU
#define HALL_ENCODER_STATE_MASK 0x07U
#define HALL_ENCODER_DEFAULT_STOP_TIMEOUT_MS 1000U

/* Set to 1 in the build configuration to include DWT profiling code. */
#ifndef HALL_ENCODER_PROFILE_ISR
#define HALL_ENCODER_PROFILE_ISR 0
#endif

#if HALL_ENCODER_PROFILE_ISR != 0 && HALL_ENCODER_PROFILE_ISR != 1
#error HALL_ENCODER_PROFILE_ISR must be 0 or 1
#endif

typedef enum
{
  HALL_ENCODER_DIRECTION_UNKNOWN = 0,
  HALL_ENCODER_DIRECTION_FORWARD = 1,
  HALL_ENCODER_DIRECTION_REVERSE = 2
} HallEncoderDirection;

typedef enum
{
  HALL_ENCODER_EVENT_NONE = 0,
  HALL_ENCODER_EVENT_INVALID_STATE = 1U << 0,
  HALL_ENCODER_EVENT_INVALID_TRANSITION = 1U << 1,
  HALL_ENCODER_EVENT_AMBIGUOUS_CAPTURE = 1U << 2,
  HALL_ENCODER_EVENT_OVERCAPTURE = 1U << 3,
  HALL_ENCODER_EVENT_TIMEOUT = 1U << 4,
  HALL_ENCODER_EVENT_DIRECTION_CHANGE = 1U << 5
} HallEncoderEventFlags;

typedef struct
{
  uint8_t pole_pairs;
  /* Six H3.H2.H1 states, in the direction called forward; index is sector. */
  uint8_t forward_sequence[HALL_ENCODER_SECTOR_COUNT];
  uint8_t invert_mask; /* Optional: zero leaves physical Hall levels unchanged. */
  uint32_t stop_timeout_ms; /* Optional: zero selects the 1000 ms default. */
} HallEncoderConfig;

typedef struct
{
  uint32_t last_transition_tick; /* TIM2 ticks of last accepted adjacent edge. */
  uint32_t interval_ticks;       /* Ticks between two accepted adjacent edges. */
  uint32_t timer_tick_hz;        /* TIM2 counter increments per second. */
  uint32_t update_count;
  uint32_t valid_transitions;
  uint32_t invalid_states;
  uint32_t invalid_transitions;
  uint32_t ambiguous_captures;
  uint32_t overcaptures;
  uint32_t timeouts;
  uint32_t reversals;
  uint8_t hall_state;            /* Logical H3.H2.H1 after invert_mask. */
  uint8_t sector;                /* 0..5 or HALL_ENCODER_SECTOR_UNKNOWN. */
  uint8_t pole_pairs;
  uint8_t previous_sector;       /* Sector before the last accepted edge. */
  uint8_t last_event_flags;
  bool sector_valid;
  bool timestamp_valid;
  bool interval_valid;
  bool stopped;
} HallEncoderSnapshot;

#if HALL_ENCODER_PROFILE_ISR
typedef struct
{
  uint32_t samples;
  uint32_t last_cycles;
  uint32_t min_cycles;
  uint32_t max_cycles;
  uint64_t total_cycles;
} HallEncoderIsrStats;
#endif

/* Call once after SystemClock_Config(), MX_GPIO_Init() and MX_TIM2_Init().
 * The configuration is read during initialization and not retained. */
bool HallEncoder_Init(const HallEncoderConfig *config);

/* Called only from the TIM2 interrupt vector; no HAL callback is used. */
void HallEncoder_TIM2_IRQHandler(void);

/* Safe in main and ordinary ISRs. The copied fields belong to one publication. */
bool HallEncoder_GetSnapshot(HallEncoderSnapshot *out);

/* Derives direction only when requested. NULL or insufficient data means unknown. */
static inline HallEncoderDirection HallEncoder_GetDirection(const HallEncoderSnapshot *snapshot)
{
  if (!snapshot || snapshot->stopped || !snapshot->timestamp_valid ||
      !snapshot->sector_valid || snapshot->sector >= HALL_ENCODER_SECTOR_COUNT ||
      snapshot->previous_sector >= HALL_ENCODER_SECTOR_COUNT)
    return HALL_ENCODER_DIRECTION_UNKNOWN;

  if ((snapshot->previous_sector + 1U) % HALL_ENCODER_SECTOR_COUNT == snapshot->sector)
    return HALL_ENCODER_DIRECTION_FORWARD;
  if ((snapshot->sector + 1U) % HALL_ENCODER_SECTOR_COUNT == snapshot->previous_sector)
    return HALL_ENCODER_DIRECTION_REVERSE;
  return HALL_ENCODER_DIRECTION_UNKNOWN;
}

/* Available only when HALL_ENCODER_PROFILE_ISR=1. Measures elapsed cycles
 * across the handler, including preemption but not exception entry/exit. */
#if HALL_ENCODER_PROFILE_ISR
bool HallEncoder_GetIsrStats(HallEncoderIsrStats *out);
#endif

#endif /* HALL_ENCODER_H */
