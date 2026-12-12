/**
  * @file    periodic_timer.c
  * @brief   TIM6 as a periodic tick for the OBD speed requests.
  *
  * TIM6 runs at 2 kHz (0.5 ms per count), so the 16-bit auto-reload allows
  * periods up to 32.7 s. The interrupt only sets a flag; the work is done
  * in the main loop.
  */
#include "periodic_timer.h"
#include "main.h"

#define TIMER_COUNT_HZ        2000U
#define COUNTS_PER_MS         (TIMER_COUNT_HZ / 1000U)
#define TIMER_IRQ_PRIORITY    6U

static TIM_HandleTypeDef htim6;
static volatile bool     tick_elapsed;
static uint32_t          current_period_ms;

static uint32_t timer_input_clock_hz(void);
static uint32_t period_to_reload(uint32_t period_ms);

void periodic_timer_init(uint32_t period_ms)
{
  htim6.Instance = TIM6;
  htim6.Init.Prescaler = (timer_input_clock_hz() / TIMER_COUNT_HZ) - 1U;
  htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim6.Init.Period = period_to_reload(period_ms);
  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;   /* new period applies after the current one */
  current_period_ms = period_ms;

  if (HAL_TIM_Base_Init(&htim6) != HAL_OK)
  {
    Error_Handler();
  }

  HAL_NVIC_SetPriority(TIM6_IRQn, TIMER_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(TIM6_IRQn);

  if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)
  {
    Error_Handler();
  }
}

void periodic_timer_set_period(uint32_t period_ms)
{
  if (period_ms != current_period_ms)
  {
    current_period_ms = period_ms;
    __HAL_TIM_SET_AUTORELOAD(&htim6, period_to_reload(period_ms));
  }
}

bool periodic_timer_elapsed(void)
{
  if (!tick_elapsed)
  {
    return false;
  }
  tick_elapsed = false;
  return true;
}

void TIM6_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim6);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6)
  {
    tick_elapsed = true;
  }
}

/* Timers on APB1 get PCLK1, doubled when the APB1 prescaler is not 1. */
static uint32_t timer_input_clock_hz(void)
{
  const uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
  const bool apb1_divided = (RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1;

  return apb1_divided ? (2U * pclk1) : pclk1;
}

static uint32_t period_to_reload(uint32_t period_ms)
{
  if (period_ms == 0U)
  {
    period_ms = 1U;
  }
  if (period_ms > PERIODIC_TIMER_MAX_MS)
  {
    period_ms = PERIODIC_TIMER_MAX_MS;
  }
  return (period_ms * COUNTS_PER_MS) - 1U;
}
