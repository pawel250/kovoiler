/**
  * @file    config.h
  * @brief   All configurable parameters of the oiler in one place.
  *
  * Modules read the active values with config_get()->field.
  * The console changes them by name with config_get_param() / config_set_param().
  * config_save() stores them in the last flash page; config_init() loads them at start-up.
  */
#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Log levels for config_t.log_level */
#define LOG_ERROR   0
#define LOG_INFO    1
#define LOG_DEBUG   2

typedef struct
{
  /* OBD / CAN */
  int32_t speed_poll_ms;      /* period of speed requests */
  int32_t obd_timeout_ms;     /* no response after this time -> speed unknown */

  /* Oiling */
  int32_t min_speed_kmh;      /* no oiling below this speed */
  int32_t dose_distance_m;    /* distance between doses */
  int32_t pulse_ms;           /* base valve open time per dose, before the temperature factor */
  int32_t pulse_max_ms;       /* safety limit for any valve pulse */

  /* Temperature compensation of the pulse length */
  /* pulse = pulse_ms * factor / 100, factor goes linearly from factor_cold_pct at temp_cold_c
     to factor_hot_pct at temp_hot_c and stays constant outside that range */
  int32_t temp_cold_c;
  int32_t temp_hot_c;
  int32_t factor_cold_pct;
  int32_t factor_hot_pct;
  int32_t temp_period_ms;     /* temperature measurement period */
  int32_t temp_offset_c;      /* calibration offset of the internal sensor */

  /* Console */
  int32_t log_level;          /* LOG_ERROR, LOG_INFO or LOG_DEBUG */
} config_t;

typedef enum
{
  CONFIG_OK,
  CONFIG_UNKNOWN_PARAM,
  CONFIG_OUT_OF_RANGE,
  CONFIG_FLASH_ERROR
} config_status_t;

/** Description of one parameter: name used in the console, unit, allowed range and default. */
typedef struct
{
  const char *name;
  const char *unit;
  size_t      offset;         /* offsetof(config_t, field) */
  int32_t     min;
  int32_t     max;
  int32_t     default_value;
} config_param_t;

/**
  * Load the configuration from flash, or defaults if flash holds no valid copy.
  * @retval true if loaded from flash, false if defaults are used
  */
bool config_init(void);

/** Active configuration (read only). */
const config_t *config_get(void);

config_status_t config_get_param(const char *name, int32_t *value);
config_status_t config_set_param(const char *name, int32_t value);

/** Restore defaults in RAM (call config_save() to make it permanent). */
void config_set_defaults(void);

/** Store the active configuration in flash. */
config_status_t config_save(void);

/** Parameter list, e.g. for "get" without a name or for "help". */
size_t config_param_count(void);
const config_param_t *config_param_at(size_t index);

/** Human-readable text for a status code. */
const char *config_status_text(config_status_t status);

#endif /* CONFIG_H */
