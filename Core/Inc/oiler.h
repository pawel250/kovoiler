/**
  * @file    oiler.h
  * @brief   Chain oiling: one pump stroke every oiler_dose_distance_m() of travelled distance.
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
} oiler_status_t;

void oiler_init(void);

/** Call from the main loop: integrates distance and starts a dose when due. */
void oiler_poll(uint32_t now_ms);

void oiler_get_status(oiler_status_t *status);

/**
  * Distance between doses. One dose is one stroke of the pump, a fixed amount of oil,
  * so the consumption is set by the distance alone:
  *   pump_ml_1000p [ul per stroke] * 1000 / oil_ml_1000km [ul per km] = metres
  * e.g. 22 ml per 1000 pulses and 11 ml per 1000 km: one stroke every 2000 m.
  */
uint32_t oiler_dose_distance_m(const config_t *cfg);

/** Oil pumped since power-up, doses and manual strokes together, in microlitres. */
uint32_t oiler_oil_used_ul(const config_t *cfg);

#endif /* OILER_H */
