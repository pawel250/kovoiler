/**
  * @file    timer_clock.h
  * @brief   Input clock of the timers.
  *          APB1: TIM2..TIM7, APB2: TIM1.
  *          A timer gets its bus clock, doubled when the bus prescaler is not 1.
  */
#ifndef TIMER_CLOCK_H
#define TIMER_CLOCK_H

#include "stm32f1xx_hal.h"

static inline uint32_t timer_clock_apb1_hz(void)
{
  const uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
  const int divided = (RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1;

  return divided ? (2U * pclk1) : pclk1;
}

static inline uint32_t timer_clock_apb2_hz(void)
{
  const uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();
  const int divided = (RCC->CFGR & RCC_CFGR_PPRE2) != RCC_CFGR_PPRE2_DIV1;

  return divided ? (2U * pclk2) : pclk2;
}

#endif /* TIMER_CLOCK_H */
