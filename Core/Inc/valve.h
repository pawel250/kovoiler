/**
  * @file    valve.h
  * @brief   Oil pump output on PB15 (active high), driven by TIM1 channel 3N in one-pulse mode.
  *
  * The output drives a 12 V piston pump through the transistor board: one pulse = one
  * stroke. (The module is named after the solenoid valve used before; "valve open"
  * means "pump energised".)
  *
  * Every pulse is preceded by a pause, so the piston always has time to return,
  * also between a dose and a manual series. The pause and the pulse are both timed by
  * the timer hardware: the pump is switched off on time even if the program hangs.
  */
#ifndef VALVE_H
#define VALVE_H

#include <stdbool.h>
#include "stm32f1xx_hal.h"

#define VALVE_GPIO_PORT     GPIOB
#define VALVE_GPIO_PIN      GPIO_PIN_15
#define VALVE_MAX_PERIOD_MS 32000U    /* pause + pulse: 16-bit counter at 2 kHz */
#define VALVE_MAX_SERIES    250U      /* pulses in one manual series */

typedef struct
{
  uint32_t pulses;          /* pulses started since power-up */
  uint32_t series_left;     /* pulses of the manual series still to be started */
} valve_stats_t;

/** Drive PB15 low (pump off). Call first thing in main(), before the clock setup. */
void valve_init(void);

/** Set up TIM1 and hand PB15 over to it. Call after the system clock is configured. */
void valve_start(void);

/**
  * Wait pause_ms, then energise the pump for pulse_ms: one stroke.
  * @retval false if busy or the times are out of range (each >= 1, sum <= VALVE_MAX_PERIOD_MS)
  */
bool valve_pulse(uint32_t pulse_ms, uint32_t pause_ms);

/**
  * Manual series of 1..VALVE_MAX_SERIES strokes (filling the oil line, calibration),
  * continued by valve_poll() with pulse_ms and pause_ms from the configuration.
  * @retval false if busy or count is out of range
  */
bool valve_series_start(uint32_t count);

/** End the series; a stroke in progress is finished. */
void valve_series_stop(void);

/** Call from the main loop: starts the next pulse of a series. */
void valve_poll(void);

/** True while the pump is energised. */
bool valve_is_open(void);

/** True during a pulse, the pause before it, or a series. */
bool valve_is_busy(void);

void valve_get_stats(valve_stats_t *stats);

/**
  * Switch the pump off immediately: stop TIM1 and turn PB15 into a plain GPIO output driven low.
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
