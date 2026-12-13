/**
  * @file    valve.h
  * @brief   Oil valve on PB15 (active high), driven by TIM1 channel 3N in one-pulse mode.
  *
  * A pulse is started by software and ended by the timer hardware, so the valve
  * closes on time even if the program hangs in the middle of a pulse.
  */
#ifndef VALVE_H
#define VALVE_H

#include <stdbool.h>
#include "stm32f1xx_hal.h"

#define VALVE_GPIO_PORT     GPIOB
#define VALVE_GPIO_PIN      GPIO_PIN_15
#define VALVE_MAX_PULSE_MS  32767U

typedef struct
{
  uint32_t pulses;          /* pulses started since power-up */
  uint32_t total_open_ms;   /* sum of their lengths */
} valve_stats_t;

/** Drive PB15 low (valve closed). Call first thing in main(), before the clock setup. */
void valve_init(void);

/** Set up TIM1 and hand PB15 over to it. Call after the system clock is configured. */
void valve_start(void);

/**
  * Open the valve for duration_ms (1..VALVE_MAX_PULSE_MS).
  * @retval false if a pulse is still running or the duration is out of range
  */
bool valve_pulse(uint32_t duration_ms);

/** True while a pulse is running. */
bool valve_is_open(void);

void valve_get_stats(valve_stats_t *stats);

/**
  * Close the valve immediately: stop TIM1 and turn PB15 into a plain GPIO output driven low.
  * Register writes only, safe in fault handlers and Error_Handler.
  * After this call valve_init() and valve_start() are needed before the next pulse.
  */
static inline void valve_force_off(void)
{
  TIM1->CR1 &= ~TIM_CR1_CEN;
  VALVE_GPIO_PORT->BSRR = (uint32_t)VALVE_GPIO_PIN << 16U;
  /* PB15 config is CRH bits 31..28: CNF = 00 (push-pull), MODE = 10 (output 2 MHz) */
  VALVE_GPIO_PORT->CRH = (VALVE_GPIO_PORT->CRH & ~(0xFUL << 28U)) | (0x2UL << 28U);
}

#endif /* VALVE_H */
