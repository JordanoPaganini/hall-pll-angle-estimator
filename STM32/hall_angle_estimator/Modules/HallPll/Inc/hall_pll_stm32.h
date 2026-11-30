#ifndef HALL_PLL_STM32_H
#define HALL_PLL_STM32_H

#include "hall_pll.h"

/* Persistent reason when startup cannot proceed. Available with logs disabled. */
extern volatile HallPllCode hall_pll_fatal_code;

HallPllCode HallPll_Start(const HallEncoderConfig *hall, const HallPllConfig *pll);
void HallPll_Service(void);

#endif
