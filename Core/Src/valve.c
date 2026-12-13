/**
  * @file    valve.c
  * @brief   Oil valve on PB1 (active high), driven by TIM3 channel 4 in one-pulse mode.
  *          The TIM3 clock is enabled in HAL_TIM_PWM_MspInit (stm32f1xx_hal_msp.c).
  *
  * TIM3 counts at 2 kHz (0.5 ms). For a pulse:
  *   CCR4 = 1, ARR = pulse length in counts, CNT = 0, start the counter.
  *   PWM mode 2: output high while CNT >= CCR4, i.e. from count 1 to ARR.
  *   One-pulse mode: the counter stops by itself at the update event (CNT back to 0,
  *   output low again).
  * Between pulses channel 4 is in "forced inactive" mode, so the output is low
  * regardless of the counter.
  */
#include "valve.h"
#include "main.h"
#include "timer_clock.h"

#define TIMER_COUNT_HZ    2000U
#define COUNTS_PER_MS     (TIMER_COUNT_HZ / 1000U)
#define PULSE_START_COUNT 1U

/* Output compare mode of channel 4 sits in CCMR2 bits 14..12; TIM_OCMODE_* are defined for bits 6..4. */
#define CH4_OCMODE_SHIFT  8U

static TIM_HandleTypeDef htim3;
static valve_stats_t     stats;

static void set_channel4_mode(uint32_t oc_mode);
static void pin_to_gpio_low(void);
static void pin_to_timer(void);

void valve_init(void)
{
  pin_to_gpio_low();
}

void valve_start(void)
{
  TIM_OC_InitTypeDef oc = {0};

  htim3.Instance = TIM3;
  htim3.Init.Prescaler = (timer_clock_apb1_hz() / TIMER_COUNT_HZ) - 1U;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 0xFFFFU;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }

  oc.OCMode = TIM_OCMODE_PWM2;
  oc.Pulse = PULSE_START_COUNT;
  oc.OCPolarity = TIM_OCPOLARITY_HIGH;
  oc.OCFastMode = TIM_OCFAST_DISABLE;

  if (HAL_TIM_PWM_ConfigChannel(&htim3, &oc, TIM_CHANNEL_4) != HAL_OK)
  {
    Error_Handler();
  }

  set_channel4_mode(TIM_OCMODE_FORCED_INACTIVE);
  htim3.Instance->CR1 |= TIM_CR1_OPM;     /* one-pulse mode */
  htim3.Instance->EGR = TIM_EGR_UG;       /* load prescaler and CCR4 now */
  TIM_CCxChannelCmd(TIM3, TIM_CHANNEL_4, TIM_CCx_ENABLE);

  pin_to_timer();
}

bool valve_pulse(uint32_t duration_ms)
{
  if (valve_is_open() || (duration_ms == 0U) || (duration_ms > VALVE_MAX_PULSE_MS))
  {
    return false;
  }

  __HAL_TIM_SET_COUNTER(&htim3, 0U);
  __HAL_TIM_SET_AUTORELOAD(&htim3, duration_ms * COUNTS_PER_MS);
  set_channel4_mode(TIM_OCMODE_PWM2);
  __HAL_TIM_ENABLE(&htim3);

  stats.pulses++;
  stats.total_open_ms += duration_ms;
  return true;
}

bool valve_is_open(void)
{
  return (htim3.Instance->CR1 & TIM_CR1_CEN) != 0U;
}

void valve_get_stats(valve_stats_t *out)
{
  *out = stats;
}

static void set_channel4_mode(uint32_t oc_mode)
{
  MODIFY_REG(htim3.Instance->CCMR2, TIM_CCMR2_OC4M, oc_mode << CH4_OCMODE_SHIFT);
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

/* PB1 = TIM3_CH4 without remap. */
static void pin_to_timer(void)
{
  GPIO_InitTypeDef gpio = {0};

  gpio.Pin = VALVE_GPIO_PIN;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(VALVE_GPIO_PORT, &gpio);
}
