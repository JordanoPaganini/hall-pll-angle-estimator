#ifndef HALL_HOST_STM32F4XX_HAL_H
#define HALL_HOST_STM32F4XX_HAL_H

#include <stdint.h>

typedef struct
{
  volatile uint32_t CR1;
  volatile uint32_t DIER;
  volatile uint32_t SR;
  volatile uint32_t CCER;
  volatile uint32_t CNT;
  volatile uint32_t PSC;
  volatile uint32_t CCR1;
  volatile uint32_t CCR2;
  volatile uint32_t CCR3;
  volatile uint32_t CCR4;
} TIM_TypeDef;

typedef struct { volatile uint32_t IDR; } GPIO_TypeDef;
typedef struct { volatile uint32_t CFGR; } RCC_TypeDef;
typedef struct { volatile uint32_t DEMCR; } CoreDebug_Type;
typedef struct { volatile uint32_t CTRL; volatile uint32_t CYCCNT; } DWT_Type;

extern TIM_TypeDef hall_test_tim2;
extern GPIO_TypeDef hall_test_gpioa;
extern RCC_TypeDef hall_test_rcc;
extern CoreDebug_Type hall_test_core_debug;
extern DWT_Type hall_test_dwt;
extern uint32_t hall_test_pclk1_hz;

#define TIM2 (&hall_test_tim2)
#define GPIOA (&hall_test_gpioa)
#define RCC (&hall_test_rcc)
#define CoreDebug (&hall_test_core_debug)
#define DWT (&hall_test_dwt)

#define RCC_CFGR_PPRE1 (7U << 10)
#define RCC_CFGR_PPRE1_2 (4U << 10)
#define TIM_SR_CC1IF (1U << 1)
#define TIM_SR_CC2IF (1U << 2)
#define TIM_SR_CC3IF (1U << 3)
#define TIM_SR_CC4IF (1U << 4)
#define TIM_SR_CC1OF (1U << 9)
#define TIM_SR_CC2OF (1U << 10)
#define TIM_SR_CC3OF (1U << 11)
#define TIM_DIER_CC1IE (1U << 1)
#define TIM_DIER_CC2IE (1U << 2)
#define TIM_DIER_CC3IE (1U << 3)
#define TIM_DIER_CC4IE (1U << 4)
#define TIM_CCER_CC1E (1U << 0)
#define TIM_CCER_CC2E (1U << 4)
#define TIM_CCER_CC3E (1U << 8)
#define TIM_CCER_CC4E (1U << 12)
#define TIM_CR1_CEN (1U << 0)
#define CoreDebug_DEMCR_TRCENA_Msk (1U << 24)
#define DWT_CTRL_CYCCNTENA_Msk (1U << 0)

static inline uint32_t HAL_RCC_GetPCLK1Freq(void)
{
  return hall_test_pclk1_hz;
}

static inline void __DMB(void) { }
static inline uint32_t __get_PRIMASK(void) { return 0U; }
static inline void __disable_irq(void) { }
static inline void __set_PRIMASK(uint32_t value) { (void)value; }

#endif
