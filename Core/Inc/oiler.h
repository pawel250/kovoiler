/**
  * @file    oiler.h
  * @brief   Chain oiling: one dose every dose_distance_m of travelled distance.
  */
#ifndef OILER_H
#define OILER_H

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

typedef struct
{
  bool     speed_ok;          /* a recent speed reading is available */
  uint32_t distance_m;        /* travelled since the last dose */
  uint32_t doses;             /* doses since power-up */
  uint32_t last_pulse_ms;     /* length of the last dose */
} oiler_status_t;

void oiler_init(void);

/** Call from the main loop: integrates distance and starts a dose when due. */
void oiler_poll(uint32_t now_ms);

void oiler_get_status(oiler_status_t *status);

/**
  * Valve open time for one dose at the given temperature:
  *   exponential curve between (temp_cold_c, pulse_cold_ms) and (temp_hot_c, pulse_hot_ms)
  *   (follows the oil viscosity; e.g. 2000 ms at 0 C and 500 ms at 20 C give 1000 ms at 10 C),
  *   pulse_cold_ms below temp_cold_c, pulse_hot_ms above temp_hot_c,
  *   limited to 1..pulse_max_ms.
  * Without a temperature reading the cold value is used (more oil rather than too little).
  */
uint32_t oiler_pulse_ms(const config_t *cfg, bool temperature_valid, int32_t celsius_x10);

#endif /* OILER_H */
