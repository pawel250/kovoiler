/**
  * @file    timer_clock.h
  * @brief   Input clock of the timers on APB1 (TIM2..TIM7).
  */
#ifndef TIMER_CLOCK_H
#define TIMER_CLOCK_H

#include "stm32f1xx_hal.h"

/** Timers on APB1 get PCLK1, doubled when the APB1 prescaler is not 1. */
static inline uint32_t timer_clock_apb1_hz(void)
{
  const uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
  const int apb1_divided = (RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1;

  return apb1_divided ? (2U * pclk1) : pclk1;
}

#endif /* TIMER_CLOCK_H */
