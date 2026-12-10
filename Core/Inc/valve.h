/**
  * @file    valve.h
  * @brief   Oil valve output (PB1, active high).
  */
#ifndef VALVE_H
#define VALVE_H

#include "stm32f1xx_hal.h"

#define VALVE_GPIO_PORT   GPIOB
#define VALVE_GPIO_PIN    GPIO_PIN_1

/** Configure PB1 as push-pull output, driven low (valve closed). Call as early as possible. */
void valve_init(void);

/**
  * Close the valve immediately with a single register write.
  * Safe to call from fault handlers and Error_Handler (no HAL, no interrupts needed).
  */
static inline void valve_force_off(void)
{
  VALVE_GPIO_PORT->BSRR = (uint32_t)VALVE_GPIO_PIN << 16U;
}

#endif /* VALVE_H */
