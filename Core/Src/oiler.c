/**
  * @file    oiler.c
  * @brief   Chain oiling: one dose every dose_distance_m of travelled distance.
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
#include "temperature.h"
#include "valve.h"
#include "stm32f1xx_hal.h"
#include <math.h>

#define DISTANCE_UNITS_PER_M   3600U

static struct
{
  uint32_t last_poll_ms;
  uint32_t distance_units;
  bool     speed_ok;
  uint32_t doses;
  uint32_t last_pulse_ms;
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
  const uint32_t dose_units = (uint32_t)cfg->dose_distance_m * DISTANCE_UNITS_PER_M;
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

  if ((speed_kmh >= (uint32_t)cfg->min_speed_kmh) && !valve_is_open())
  {
    start_dose(cfg);
  }
}

void oiler_get_status(oiler_status_t *status)
{
  status->speed_ok = oiler.speed_ok;
  status->distance_m = oiler.distance_units / DISTANCE_UNITS_PER_M;
  status->doses = oiler.doses;
  status->last_pulse_ms = oiler.last_pulse_ms;
}

uint32_t oiler_pulse_ms(const config_t *cfg, bool temperature_valid, int32_t celsius_x10)
{
  const int32_t cold_x10 = cfg->temp_cold_c * 10;
  const int32_t hot_x10 = cfg->temp_hot_c * 10;
  int32_t pulse;

  if (!temperature_valid || (celsius_x10 <= cold_x10))
  {
    pulse = cfg->pulse_cold_ms;
  }
  else if (celsius_x10 >= hot_x10)
  {
    pulse = cfg->pulse_hot_ms;
  }
  else
  {
    /* Exponential curve through (cold, pulse_cold) and (hot, pulse_hot); here cold < hot.
       Oil viscosity falls roughly exponentially with temperature, so the time needed
       for the same amount of oil does too:
         pulse = pulse_cold * (pulse_hot / pulse_cold) ^ fraction,
       where fraction goes from 0 at temp_cold_c to 1 at temp_hot_c. */
    const float fraction = (float)(celsius_x10 - cold_x10) / (float)(hot_x10 - cold_x10);
    const float ratio = (float)cfg->pulse_hot_ms / (float)cfg->pulse_cold_ms;
    pulse = (int32_t)lroundf((float)cfg->pulse_cold_ms * expf(fraction * logf(ratio)));
  }

  if (pulse < 1)
  {
    pulse = 1;
  }
  if (pulse > cfg->pulse_max_ms)
  {
    pulse = cfg->pulse_max_ms;
  }
  return (uint32_t)pulse;
}

static bool read_recent_speed(const config_t *cfg, uint8_t *speed_kmh)
{
  uint32_t age_ms;
  const uint32_t max_age_ms = (uint32_t)cfg->speed_poll_ms + (uint32_t)cfg->obd_timeout_ms;

  return obd_get_speed(speed_kmh, &age_ms) && (age_ms <= max_age_ms);
}

static void start_dose(const config_t *cfg)
{
  int32_t celsius_x10 = 0;
  const bool temperature_valid = temperature_get(&celsius_x10);
  const uint32_t pulse_ms = oiler_pulse_ms(cfg, temperature_valid, celsius_x10);

  if (!valve_pulse(pulse_ms))
  {
    return;   /* try again on the next poll */
  }

  oiler.distance_units = 0U;
  oiler.doses++;
  oiler.last_pulse_ms = pulse_ms;

  if (cfg->log_level >= LOG_INFO)
  {
    serial_printf("Dose %lu: valve open %lu ms\r\n", (unsigned long)oiler.doses, (unsigned long)pulse_ms);
  }
}
