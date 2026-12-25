/**
  * @file    valve.c
  * @brief   Oil pump output on PB15 (active high), driven by TIM1 channel 3N in one-pulse mode.
  *          The TIM1 clock is enabled in HAL_TIM_PWM_MspInit (stm32f1xx_hal_msp.c).
  *
  * PB15 is TIM1_CH3N (complementary output of channel 3, default mapping).
  * Only CH3N is enabled (CC3E = 0, CC3NE = 1), so PB15 follows OC3REF directly,
  * active high. The other TIM1 pins (PA10 CH3, PB13 CH1N used by CAN2) stay untouched.
  *
  * TIM1 counts at 2 kHz (0.5 ms). For a pulse:
  *   CCR3 = pause, ARR = pause + pulse - 1 (in counts), CNT = 0, start the counter.
  *   PWM mode 2: OC3REF low for the pause, then high while CNT >= CCR3, up to ARR.
  *   One-pulse mode: the counter stops by itself at the update event (CNT back to 0,
  *   output low again).
  * Between pulses channel 3 is in "forced inactive" mode, so the output is low
  * regardless of the counter.
  */
#include "valve.h"
#include "config.h"
#include "main.h"
#include "timer_clock.h"

#define TIMER_COUNT_HZ    2000U
#define COUNTS_PER_MS     (TIMER_COUNT_HZ / 1000U)

_Static_assert(VALVE_MAX_PERIOD_MS * COUNTS_PER_MS <= 0xFFFFU, "period does not fit in the counter");

static TIM_HandleTypeDef htim1;
static valve_stats_t     stats;

static bool timer_running(void);
static bool start_pulse(uint32_t pulse_ms, uint32_t pause_ms);
static void set_channel3_mode(uint32_t oc_mode);
static void pin_to_gpio_low(void);
static void pin_to_timer(void);

void valve_init(void)
{
  pin_to_gpio_low();
}

void valve_start(void)
{
  TIM_OC_InitTypeDef oc = {0};

  htim1.Instance = TIM1;
  htim1.Init.Prescaler = (timer_clock_apb2_hz() / TIMER_COUNT_HZ) - 1U;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 0xFFFFU;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0U;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }

  oc.OCMode = TIM_OCMODE_PWM2;
  oc.Pulse = 1U;                            /* set for every pulse in valve_pulse() */
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  oc.OCIdleState = TIM_OCIDLESTATE_RESET;
  oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  oc.OCFastMode = TIM_OCFAST_DISABLE;

  if (HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_3) != HAL_OK)
  {
    Error_Handler();
  }

  set_channel3_mode(TIM_OCMODE_FORCED_INACTIVE);
  htim1.Instance->CR1 |= TIM_CR1_OPM;       /* one-pulse mode */
  htim1.Instance->EGR = TIM_EGR_UG;         /* load prescaler and CCR3 now */
  htim1.Instance->CCER |= TIM_CCER_CC3NE;   /* enable CH3N only */
  __HAL_TIM_MOE_ENABLE(&htim1);             /* advanced timer: main output enable */

  pin_to_timer();
}

bool valve_pulse(uint32_t pulse_ms, uint32_t pause_ms)
{
  if (valve_is_busy())
  {
    return false;
  }
  return start_pulse(pulse_ms, pause_ms);
}

bool valve_series_start(uint32_t count)
{
  if (valve_is_busy() || (count == 0U) || (count > VALVE_MAX_SERIES))
  {
    return false;
  }
  stats.series_left = count;
  valve_poll();
  return true;
}

void valve_series_stop(void)
{
  stats.series_left = 0U;
}

void valve_poll(void)
{
  const config_t *cfg = config_get();

  if ((stats.series_left > 0U) && !timer_running() &&
      start_pulse((uint32_t)cfg->pulse_ms, (uint32_t)cfg->pause_ms))
  {
    stats.series_left--;
  }
}

bool valve_is_open(void)
{
  return timer_running() && (htim1.Instance->CNT >= htim1.Instance->CCR3);
}

bool valve_is_busy(void)
{
  return timer_running() || (stats.series_left > 0U);
}

void valve_get_stats(valve_stats_t *out)
{
  *out = stats;
}

static bool timer_running(void)
{
  return (htim1.Instance->CR1 & TIM_CR1_CEN) != 0U;
}

/* One pause + pulse. The timer must be stopped. */
static bool start_pulse(uint32_t pulse_ms, uint32_t pause_ms)
{
  if ((pulse_ms == 0U) || (pause_ms == 0U) || (pulse_ms > VALVE_MAX_PERIOD_MS) ||
      (pause_ms > (VALVE_MAX_PERIOD_MS - pulse_ms)))
  {
    return false;
  }

  /* Output forced low while the timing changes; UG loads CCR3 (preloaded) and clears CNT. */
  set_channel3_mode(TIM_OCMODE_FORCED_INACTIVE);
  __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, pause_ms * COUNTS_PER_MS);
  __HAL_TIM_SET_AUTORELOAD(&htim1, ((pause_ms + pulse_ms) * COUNTS_PER_MS) - 1U);
  htim1.Instance->EGR = TIM_EGR_UG;
  set_channel3_mode(TIM_OCMODE_PWM2);
  __HAL_TIM_ENABLE(&htim1);

  stats.pulses++;
  return true;
}

/* Output compare mode of channel 3: CCMR2 bits 6..4, same position as TIM_OCMODE_* values. */
static void set_channel3_mode(uint32_t oc_mode)
{
  MODIFY_REG(htim1.Instance->CCMR2, TIM_CCMR2_OC3M, oc_mode);
}

static void pin_to_gpio_low(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* Output latch low before the pin becomes an output. */
  HAL_GPIO_WritePin(VALVE_GPIO_PORT, VALVE_GPIO_PIN, GPIO_PIN_RESET);

  gpio.Pin = VALVE_GPIO_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(VALVE_GPIO_PORT, &gpio);
}

/* PB15 = TIM1_CH3N without remap. */
static void pin_to_timer(void)
{
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = VALVE_GPIO_PIN;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(VALVE_GPIO_PORT, &gpio);
}
