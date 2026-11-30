#include "hall_pll_stm32.h"
#include "hall_pll_log.h"
#include "stm32f4xx_hal.h"
#include <stdatomic.h>

volatile HallPllCode hall_pll_fatal_code;
static atomic_bool due;

#if HALL_PLL_LOG_LEVEL
#include <string.h>

static char terminal[96];
static size_t sent, length;

static bool enqueue_terminal(const char *line, size_t size)
{
  if (size > sizeof terminal || sent != length) return false;
  memcpy(terminal, line, size);
  sent = 0U;
  length = size;
  return true;
}

static void service_terminal(void)
{
  /* SWO uses ITM port 0. Never wait for a debugger or a full FIFO. */
  if ((CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk) == 0U ||
      (ITM->TCR & ITM_TCR_ITMENA_Msk) == 0U || (ITM->TER & 1U) == 0U) return;
  for (unsigned i = 0U; i < 8U && sent < length && ITM->PORT[0].u32; ++i)
    ITM->PORT[0].u8 = (uint8_t)terminal[sent++];
  if (sent == length) HallPll_LogDrain(enqueue_terminal);
}
#endif

static HallPllCode fail(HallPllCode code)
{
  hall_pll_fatal_code = code;
  /* The core already queued the configuration failure. */
#if HALL_PLL_LOG_LEVEL
  if (code != HALL_PLL_BAD_CONFIG)
    PLL_LOG(HALL_PLL_LOG_CRITICAL, code, 0U, 0, "startup");
#endif
  return code;
}

HallPllCode HallPll_Start(const HallEncoderConfig *hall, const HallPllConfig *pll)
{
#if HALL_PLL_LOG_LEVEL
  /* CubeMX parks unused pins in analog mode. Reserve PB3 only in log builds. */
  __HAL_RCC_GPIOB_CLK_ENABLE();
  GPIO_InitTypeDef swo = {.Pin = GPIO_PIN_3, .Mode = GPIO_MODE_AF_PP,
      .Pull = GPIO_NOPULL, .Speed = GPIO_SPEED_FREQ_VERY_HIGH, .Alternate = GPIO_AF0_TRACE};
  HAL_GPIO_Init(GPIOB, &swo);
#endif
  HallEncoderSnapshot observation;
  if (!HallEncoder_Init(hall) || !HallEncoder_GetSnapshot(&observation))
    return fail(HALL_PLL_HALL_INIT);

  uint32_t clock = HAL_RCC_GetPCLK1Freq();
  if ((RCC->CFGR & RCC_CFGR_PPRE1_2) != 0U) clock *= 2U;
  if (clock < HALL_PLL_RATE_HZ || clock % HALL_PLL_RATE_HZ != 0U ||
      clock / HALL_PLL_RATE_HZ > 65536U)
    return fail(HALL_PLL_SCHEDULER_INIT);

  HallPllCode code = HallPll_Init(pll, &observation, TIM2->CNT);
  if (code != HALL_PLL_OK) return fail(code);

  __HAL_RCC_TIM7_CLK_ENABLE();
  TIM7->PSC = 0U;
  TIM7->ARR = clock / HALL_PLL_RATE_HZ - 1U;
  TIM7->EGR = TIM_EGR_UG;
  TIM7->SR = 0U;
  HAL_NVIC_SetPriority(TIM7_IRQn, 2U, 0U);
  HAL_NVIC_EnableIRQ(TIM7_IRQn);
  TIM7->DIER = TIM_DIER_UIE;
  TIM7->CR1 = TIM_CR1_CEN;
  return HALL_PLL_OK;
}

void TIM7_IRQHandler(void)
{
  TIM7->SR = 0U;
  atomic_store_explicit(&due, true, memory_order_relaxed);
  __SEV();
}

void HallPll_Service(void)
{
  if (atomic_exchange_explicit(&due, false, memory_order_relaxed)) {
    HallEncoderSnapshot observation;
    bool hall_ok = HallEncoder_GetSnapshot(&observation);
    HallPllCode code = HallPll_Update(hall_ok ? &observation : NULL, TIM2->CNT);
    if (code != HALL_PLL_OK) {
      hall_pll_fatal_code = code;
      TIM7->CR1 = 0U;
      HAL_NVIC_DisableIRQ(TIM7_IRQn);
    }
  }
#if HALL_PLL_LOG_LEVEL
  service_terminal();
#endif
}
