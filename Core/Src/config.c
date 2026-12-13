/**
  * @file    config.c
  * @brief   All configurable parameters of the oiler in one place.
  *
  * Flash layout (last 2 KB page, see CONFIG region in the linker script):
  *   magic | version | size | config_t values | CRC-32
  * If anything does not match (empty flash, older firmware, damaged data),
  * defaults are used.
  */
#include "config.h"
#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <string.h>

#define CONFIG_MAGIC    0x4B4F5643U   /* "KOVC" */
#define CONFIG_VERSION  2U            /* increase when config_t changes */

#define PARAM(field, unit, min, max, def) \
  { #field, unit, offsetof(config_t, field), min, max, def }

static const config_param_t params[] =
{
  /* Oiling defaults:
     dose distance from the previous oiler: at 50 km/h one dose every 90 s (= 1250 m).
     Valve open time = pulse_ms * factor / 100, factor linear between the two points
     and constant outside them:
       0 C  -> 400 % -> 2000 ms
       20 C ->         1065 ms
       40 C ->  25 % ->  125 ms */
  /*     field            unit     min     max      default */
  PARAM(speed_poll_ms,    "ms",    100,    10000,   1000),
  PARAM(obd_timeout_ms,   "ms",    100,    10000,   1000),
  PARAM(min_speed_kmh,    "km/h",  0,      100,     10),
  PARAM(dose_distance_m,  "m",     100,    50000,   1250),
  PARAM(pulse_ms,         "ms",    10,     10000,   500),
  PARAM(pulse_max_ms,     "ms",    10,     10000,   3000),
  PARAM(temp_cold_c,      "C",     -40,    50,      0),
  PARAM(temp_hot_c,       "C",     -40,    80,      40),
  PARAM(factor_cold_pct,  "%",     10,     500,     400),
  PARAM(factor_hot_pct,   "%",     10,     500,     25),
  PARAM(temp_period_ms,   "ms",    500,    60000,   5000),
  PARAM(temp_offset_c,    "C",     -50,    50,      0),
  PARAM(log_level,        "",      LOG_ERROR, LOG_DEBUG, LOG_INFO),
};

#define PARAM_COUNT  (sizeof(params) / sizeof(params[0]))

/* Every field of config_t must be listed in params[]. */
_Static_assert(sizeof(config_t) == PARAM_COUNT * sizeof(int32_t), "params[] does not match config_t");

typedef struct
{
  uint32_t magic;
  uint32_t version;
  uint32_t size;
  config_t values;
  uint32_t crc;
} config_record_t;

/* Defined in the linker script. */
extern const uint32_t _config_flash_start[];

static config_t config;

static int32_t *field_of(config_t *cfg, const config_param_t *param);
static const config_param_t *find_param(const char *name);
static bool values_in_range(const config_t *cfg);
static uint32_t crc32(const void *data, size_t length);

bool config_init(void)
{
  const config_record_t *stored = (const config_record_t *)_config_flash_start;

  if ((stored->magic == CONFIG_MAGIC) &&
      (stored->version == CONFIG_VERSION) &&
      (stored->size == sizeof(config_t)) &&
      (stored->crc == crc32(stored, offsetof(config_record_t, crc))) &&
      values_in_range(&stored->values))
  {
    config = stored->values;
    return true;
  }

  config_set_defaults();
  return false;
}

const config_t *config_get(void)
{
  return &config;
}

config_status_t config_get_param(const char *name, int32_t *value)
{
  const config_param_t *param = find_param(name);

  if (param == NULL)
  {
    return CONFIG_UNKNOWN_PARAM;
  }

  *value = *field_of(&config, param);
  return CONFIG_OK;
}

config_status_t config_set_param(const char *name, int32_t value)
{
  const config_param_t *param = find_param(name);

  if (param == NULL)
  {
    return CONFIG_UNKNOWN_PARAM;
  }
  if ((value < param->min) || (value > param->max))
  {
    return CONFIG_OUT_OF_RANGE;
  }

  *field_of(&config, param) = value;
  return CONFIG_OK;
}

void config_set_defaults(void)
{
  for (size_t i = 0U; i < PARAM_COUNT; i++)
  {
    *field_of(&config, &params[i]) = params[i].default_value;
  }
}

config_status_t config_save(void)
{
  config_record_t record;
  FLASH_EraseInitTypeDef erase = {0};
  uint32_t page_error;
  uint32_t address = (uint32_t)_config_flash_start;
  const uint32_t *word = (const uint32_t *)&record;
  config_status_t status = CONFIG_OK;

  record.magic = CONFIG_MAGIC;
  record.version = CONFIG_VERSION;
  record.size = sizeof(config_t);
  record.values = config;
  record.crc = crc32(&record, offsetof(config_record_t, crc));

  erase.TypeErase = FLASH_TYPEERASE_PAGES;
  erase.PageAddress = address;
  erase.NbPages = 1U;

  HAL_FLASH_Unlock();

  if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK)
  {
    status = CONFIG_FLASH_ERROR;
  }

  for (size_t i = 0U; (status == CONFIG_OK) && (i < sizeof(record) / sizeof(uint32_t)); i++)
  {
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + (i * 4U), word[i]) != HAL_OK)
    {
      status = CONFIG_FLASH_ERROR;
    }
  }

  HAL_FLASH_Lock();

  if ((status == CONFIG_OK) && (memcmp(_config_flash_start, &record, sizeof(record)) != 0))
  {
    status = CONFIG_FLASH_ERROR;
  }

  return status;
}

size_t config_param_count(void)
{
  return PARAM_COUNT;
}

const config_param_t *config_param_at(size_t index)
{
  return (index < PARAM_COUNT) ? &params[index] : NULL;
}

const char *config_status_text(config_status_t status)
{
  switch (status)
  {
    case CONFIG_OK:            return "OK";
    case CONFIG_UNKNOWN_PARAM: return "unknown parameter";
    case CONFIG_OUT_OF_RANGE:  return "value out of range";
    case CONFIG_FLASH_ERROR:   return "flash write error";
    default:                   return "error";
  }
}

static int32_t *field_of(config_t *cfg, const config_param_t *param)
{
  return (int32_t *)((uint8_t *)cfg + param->offset);
}

static const config_param_t *find_param(const char *name)
{
  for (size_t i = 0U; i < PARAM_COUNT; i++)
  {
    if (strcmp(params[i].name, name) == 0)
    {
      return &params[i];
    }
  }
  return NULL;
}

static bool values_in_range(const config_t *cfg)
{
  for (size_t i = 0U; i < PARAM_COUNT; i++)
  {
    int32_t value = *field_of((config_t *)cfg, &params[i]);

    if ((value < params[i].min) || (value > params[i].max))
    {
      return false;
    }
  }
  return true;
}

/* CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320), bitwise: small and fast enough for ~70 bytes. */
static uint32_t crc32(const void *data, size_t length)
{
  const uint8_t *bytes = (const uint8_t *)data;
  uint32_t crc = 0xFFFFFFFFU;

  for (size_t i = 0U; i < length; i++)
  {
    crc ^= bytes[i];
    for (uint8_t bit = 0U; bit < 8U; bit++)
    {
      crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
    }
  }
  return ~crc;
}
