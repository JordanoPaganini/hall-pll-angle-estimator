#ifndef HALL_PLL_LOG_H
#define HALL_PLL_LOG_H

#include "hall_pll.h"

#define HALL_PLL_LOG_OFF 0
#define HALL_PLL_LOG_CRITICAL 1
#define HALL_PLL_LOG_WARNING 2
#define HALL_PLL_LOG_INFO1 3
#define HALL_PLL_LOG_INFO2 4

#ifndef HALL_PLL_LOG_LEVEL
#define HALL_PLL_LOG_LEVEL HALL_PLL_LOG_OFF
#endif
#if HALL_PLL_LOG_LEVEL < HALL_PLL_LOG_OFF || HALL_PLL_LOG_LEVEL > HALL_PLL_LOG_INFO2
#error Invalid HALL_PLL_LOG_LEVEL
#endif

#define HALL_PLL_DETAIL_RESIDUAL 1U
#define HALL_PLL_DETAIL_SPEED 2U
#define HALL_PLL_DETAIL_GAIN 4U

#if HALL_PLL_LOG_LEVEL
#include <stddef.h>

/* Foreground only. Transport accepts a whole line or declines immediately. */
typedef bool (*HallPllTerminalWrite)(const char *line, size_t length);
void HallPll_LogDrain(HallPllTerminalWrite write);
void HallPll_LogSetDetails(uint32_t mask);
void HallPll_LogRecord(unsigned level, unsigned code, uint32_t tick,
                       int32_t value, const char *field);

#define PLL_LOG(level, ...) do { \
  if ((level) <= HALL_PLL_LOG_LEVEL) HallPll_LogRecord((level), __VA_ARGS__); \
} while (0)

#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
extern uint32_t hall_pll_log_details;
#define PLL_DETAIL(mask, tick, value, field) do { \
  if ((hall_pll_log_details & (mask)) != 0U) \
    PLL_LOG(HALL_PLL_LOG_INFO2, 0x100U, (tick), (value), (field)); \
} while (0)
#endif
#else
#define PLL_LOG(...) ((void)0)
#endif

#ifndef PLL_DETAIL
#define PLL_DETAIL(...) ((void)0)
#endif

#endif
