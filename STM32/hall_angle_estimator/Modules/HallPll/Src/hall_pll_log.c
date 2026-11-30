#include "hall_pll_log.h"

#if HALL_PLL_LOG_LEVEL
#include <inttypes.h>
#include <stdio.h>

#define RECORDS 8U

static struct {
  unsigned level, code;
  uint32_t tick;
  int32_t value;
  const char *field;
} records[RECORDS];
static unsigned first, count;

#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
uint32_t hall_pll_log_details;
#endif

void HallPll_LogSetDetails(uint32_t mask)
{
#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
  const uint32_t supported = HALL_PLL_DETAIL_RESIDUAL | HALL_PLL_DETAIL_SPEED | HALL_PLL_DETAIL_GAIN;
#else
  const uint32_t supported = 0U;
#endif
  if ((mask & ~supported) != 0U)
    PLL_LOG(HALL_PLL_LOG_WARNING, HALL_PLL_LOG_MASK, 0U, 0, "invalid_detail_mask");
#if HALL_PLL_LOG_LEVEL >= HALL_PLL_LOG_INFO2
  hall_pll_log_details = mask & supported;
#endif
}

void HallPll_LogRecord(unsigned level, unsigned code, uint32_t tick,
                       int32_t value, const char *field)
{
  if (level < HALL_PLL_LOG_CRITICAL || level > HALL_PLL_LOG_LEVEL || field == NULL) return;
  if (count == RECORDS) {
    /* Retain a terminal failure even if the debugger has not drained earlier messages. */
    if (records[first].level == HALL_PLL_LOG_CRITICAL && level != HALL_PLL_LOG_CRITICAL)
      return;
    first = (first + 1U) % RECORDS;
    --count;
  }
  unsigned i = (first + count) % RECORDS;
  records[i].level = level;
  records[i].code = code;
  records[i].tick = tick;
  records[i].value = value;
  records[i].field = field;
  ++count;
}

void HallPll_LogDrain(HallPllTerminalWrite write)
{
  static const char *const levels[] = {"OFF", "CRITICAL", "WARNING", "INFO1", "INFO2"};
  if (write == NULL || count == 0U) return;
  unsigned i = first;
  char line[96];
  int n = snprintf(line, sizeof line, "%03X %s tick=%" PRIu32 " %s=%" PRId32 "\n",
                   records[i].code, levels[records[i].level], records[i].tick,
                   records[i].field, records[i].value);
  if (n <= 0 || (size_t)n >= sizeof line || write(line, (size_t)n)) {
    first = (first + 1U) % RECORDS;
    --count;
  }
}
#endif
