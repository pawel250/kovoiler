/**
  * @file    valve.c
  * @brief   Oil valve output (PB1, active high).
  */
#include "valve.h"

void valve_init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* Set the output latch low before switching the pin to output mode,
     so the valve never sees a high level during configuration. */
  valve_force_off();

  gpio.Pin = VALVE_GPIO_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(VALVE_GPIO_PORT, &gpio);

  valve_force_off();
}
