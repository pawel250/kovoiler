/**
  * @file    periodic_timer.h
  * @brief   TIM6 as a periodic tick for the OBD speed requests.
  */
#ifndef PERIODIC_TIMER_H
#define PERIODIC_TIMER_H

#include <stdbool.h>
#include <stdint.h>

#define PERIODIC_TIMER_MAX_MS  32767U

/** Start TIM6 with the given period (1..PERIODIC_TIMER_MAX_MS ms). */
void periodic_timer_init(uint32_t period_ms);

/** Change the period; takes effect from the next tick. */
void periodic_timer_set_period(uint32_t period_ms);

/** True once after every tick (the flag is cleared by this call). */
bool periodic_timer_elapsed(void);

#endif /* PERIODIC_TIMER_H */
