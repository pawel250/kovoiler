/**
  * @file    valve.c
  * @brief   Oil valve on PB15 (active high), driven by TIM1 channel 3N in one-pulse mode.
  *          The TIM1 clock is enabled in HAL_TIM_PWM_MspInit (stm32f1xx_hal_msp.c).
  *
  * PB15 is TIM1_CH3N (complementary output of channel 3, default mapping).
  * Only CH3N is enabled (CC3E = 0, CC3NE = 1), so PB15 follows OC3REF directly,
  * active high. The other TIM1 pins (PA10 CH3, PB13 CH1N used by CAN2) stay untouched.
  *
  * TIM1 counts at 2 kHz (0.5 ms). For a pulse:
  *   CCR3 = 1, ARR = pulse length in counts, CNT = 0, start the counter.
  *   PWM mode 2: OC3REF high while CNT >= CCR3, i.e. from count 1 to ARR.
  *   One-pulse mode: the counter stops by itself at the update event (CNT back to 0,
  *   output low again).
  * Between pulses channel 3 is in "forced inactive" mode, so the output is low
  * regardless of the counter.
  */
#include "valve.h"
#include "main.h"
#include "timer_clock.h"

#define TIMER_COUNT_HZ    2000U
#define COUNTS_PER_MS     (TIMER_COUNT_HZ / 1000U)
#define PULSE_START_COUNT 1U

static TIM_HandleTypeDef htim1;
static valve_stats_t     stats;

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
  oc.Pulse = PULSE_START_COUNT;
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

bool valve_pulse(uint32_t duration_ms)
{
  if (valve_is_open() || (duration_ms == 0U) || (duration_ms > VALVE_MAX_PULSE_MS))
  {
    return false;
  }

  __HAL_TIM_SET_COUNTER(&htim1, 0U);
  __HAL_TIM_SET_AUTORELOAD(&htim1, duration_ms * COUNTS_PER_MS);
  set_channel3_mode(TIM_OCMODE_PWM2);
  __HAL_TIM_ENABLE(&htim1);

  stats.pulses++;
  stats.total_open_ms += duration_ms;
  return true;
}

bool valve_is_open(void)
{
  return (htim1.Instance->CR1 & TIM_CR1_CEN) != 0U;
}

void valve_get_stats(valve_stats_t *out)
{
  *out = stats;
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
