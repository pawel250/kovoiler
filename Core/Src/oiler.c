/**
  * @file    oiler.c
  * @brief   Chain oiling: one pump stroke every oiler_dose_distance_m() of travelled distance.
  *
  * Distance is integrated from the OBD speed on every poll:
  *   distance += speed [km/h] * dt [ms]
  * which counts in units of 1/3600 m (1 km/h for 1 ms = 1000 m / 3600 000).
  * Keeping these units avoids rounding errors at low speed and small dt.
  *
  * Rules:
  *   - no recent speed (older than speed_poll_ms + obd_timeout_ms): distance is not counted
  *   - dose due, but speed below min_speed_kmh: wait until the speed is high enough
  *   - after a dose the distance starts again from 0
  */
#include "oiler.h"
#include "obd.h"
#include "serial.h"
#include "valve.h"
#include "stm32f1xx_hal.h"

#define DISTANCE_UNITS_PER_M   3600U

static struct
{
  uint32_t last_poll_ms;
  uint32_t distance_units;
  bool     speed_ok;
  uint32_t doses;
} oiler;

static bool read_recent_speed(const config_t *cfg, uint8_t *speed_kmh);
static void start_dose(const config_t *cfg);

void oiler_init(void)
{
  oiler.last_poll_ms = HAL_GetTick();
  oiler.distance_units = 0U;
}

void oiler_poll(uint32_t now_ms)
{
  const config_t *cfg = config_get();
  const uint32_t dt_ms = now_ms - oiler.last_poll_ms;
  const uint32_t dose_units = oiler_dose_distance_m(cfg) * DISTANCE_UNITS_PER_M;
  uint8_t speed_kmh;

  oiler.last_poll_ms = now_ms;
  oiler.speed_ok = read_recent_speed(cfg, &speed_kmh);

  if (!oiler.speed_ok)
  {
    return;
  }

  oiler.distance_units += (uint32_t)speed_kmh * dt_ms;

  if (oiler.distance_units < dose_units)
  {
    return;
  }

  /* Dose is due. Do not count further while waiting, so the counter cannot overflow. */
  oiler.distance_units = dose_units;

  if ((speed_kmh >= (uint32_t)cfg->min_speed_kmh) && !valve_is_busy())
  {
    start_dose(cfg);
  }
}

void oiler_get_status(oiler_status_t *status)
{
  status->speed_ok = oiler.speed_ok;
  status->distance_m = oiler.distance_units / DISTANCE_UNITS_PER_M;
  status->doses = oiler.doses;
}

uint32_t oiler_dose_distance_m(const config_t *cfg)
{
  const uint32_t oil = (uint32_t)cfg->oil_ml_1000km;

  return (((uint32_t)cfg->pump_ml_1000p * 1000U) + (oil / 2U)) / oil;
}

uint32_t oiler_oil_used_ul(const config_t *cfg)
{
  valve_stats_t stats;

  valve_get_stats(&stats);
  return stats.pulses * (uint32_t)cfg->pump_ml_1000p;   /* ml per 1000 pulses = ul per pulse */
}

static bool read_recent_speed(const config_t *cfg, uint8_t *speed_kmh)
{
  uint32_t age_ms;
  const uint32_t max_age_ms = (uint32_t)cfg->speed_poll_ms + (uint32_t)cfg->obd_timeout_ms;

  return obd_get_speed(speed_kmh, &age_ms) && (age_ms <= max_age_ms);
}

static void start_dose(const config_t *cfg)
{
  if (!valve_pulse((uint32_t)cfg->pulse_ms, (uint32_t)cfg->pause_ms))
  {
    return;   /* try again on the next poll */
  }

  oiler.distance_units = 0U;
  oiler.doses++;

  if (cfg->log_level >= LOG_INFO)
  {
    serial_printf("Dose %lu: pump pulse %ld ms\r\n", (unsigned long)oiler.doses, (long)cfg->pulse_ms);
  }
}
