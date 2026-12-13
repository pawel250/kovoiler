/**
  * @file    temperature.c
  * @brief   Temperature from the internal sensor of the STM32 (ADC1, channel 16).
  *          The ADC clock is enabled in HAL_ADC_MspInit (stm32f1xx_hal_msp.c).
  *
  * Datasheet STM32F105 (typical values):
  *   V25       = 1.43 V   sensor voltage at 25 C
  *   Avg_Slope = 4.3 mV/C (voltage falls when temperature rises)
  *   T = (V25 - Vsense) / Avg_Slope + 25
  * Required sampling time >= 17.1 us; 239.5 ADC cycles give 20..40 us.
  *
  * One measurement = average of SAMPLES_PER_MEASUREMENT conversions.
  * Measurements are smoothed with an exponential filter (1/FILTER_DIVIDER of each new value).
  */
#include "temperature.h"
#include "config.h"
#include "serial.h"
#include "main.h"
#include <stdio.h>
#include <stdlib.h>

#define VDDA_MV                   3300   /* ADC reference = supply voltage */
#define ADC_FULL_SCALE            4096
#define V25_MV                    1430
#define AVG_SLOPE_UV_PER_C        4300   /* 4.3 mV/C */

#define ADC_MAX_CLOCK_HZ          14000000U
#define SAMPLES_PER_MEASUREMENT   8U
#define CONVERSION_TIMEOUT_MS     5U
#define FILTER_DIVIDER            4

static ADC_HandleTypeDef hadc1;

static struct
{
  bool     valid;
  int32_t  filtered_x10;     /* without offset */
  uint32_t last_measurement_ms;
  bool     simulated;
  int32_t  simulated_x10;
} temperature;

static void adc_set_clock(void);
static bool adc_read_average(uint32_t *average);
static void measure(void);

void temperature_init(void)
{
  ADC_ChannelConfTypeDef channel = {0};

  adc_set_clock();

  hadc1.Instance = ADC1;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.NbrOfConversion = 1U;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;

  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /* Channel 16 also switches the sensor on (TSVREFE). */
  channel.Channel = ADC_CHANNEL_TEMPSENSOR;
  channel.Rank = ADC_REGULAR_RANK_1;
  channel.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;

  if ((HAL_ADC_ConfigChannel(&hadc1, &channel) != HAL_OK) ||
      (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK))
  {
    Error_Handler();
  }

  temperature.valid = false;
  measure();
  temperature.last_measurement_ms = HAL_GetTick();
}

void temperature_poll(uint32_t now_ms)
{
  if ((now_ms - temperature.last_measurement_ms) >= (uint32_t)config_get()->temp_period_ms)
  {
    temperature.last_measurement_ms = now_ms;
    measure();
  }
}

bool temperature_get(int32_t *celsius_x10)
{
  if (temperature.simulated)
  {
    *celsius_x10 = temperature.simulated_x10;
    return true;
  }

  *celsius_x10 = temperature.filtered_x10 + (config_get()->temp_offset_c * 10);
  return temperature.valid;
}

void temperature_simulate(int32_t celsius_x10)
{
  temperature.simulated_x10 = celsius_x10;
  temperature.simulated = true;
}

void temperature_simulate_off(void)
{
  temperature.simulated = false;
}

bool temperature_is_simulated(void)
{
  return temperature.simulated;
}

int32_t temperature_adc_to_celsius_x10(uint32_t adc_raw)
{
  const int32_t vsense_mv = ((int32_t)adc_raw * VDDA_MV) / ADC_FULL_SCALE;

  /* (V25 - Vsense) / slope, in tenths of a degree: mV * 10 * 1000 / uV-per-C */
  return (((V25_MV - vsense_mv) * 10000) / AVG_SLOPE_UV_PER_C) + 250;
}

void temperature_format(int32_t celsius_x10, char *buffer, uint32_t size)
{
  const int32_t magnitude = labs(celsius_x10);

  (void)snprintf(buffer, size, "%s%ld.%ld", (celsius_x10 < 0) ? "-" : "",
                 (long)(magnitude / 10), (long)(magnitude % 10));
}

/* ADC clock = PCLK2 / 2, 4, 6 or 8: take the fastest one that does not exceed 14 MHz. */
static void adc_set_clock(void)
{
  static const struct { uint32_t divider; uint32_t setting; } options[] =
  {
    { 2U, RCC_ADCPCLK2_DIV2 },
    { 4U, RCC_ADCPCLK2_DIV4 },
    { 6U, RCC_ADCPCLK2_DIV6 },
    { 8U, RCC_ADCPCLK2_DIV8 },
  };
  RCC_PeriphCLKInitTypeDef clock = {0};
  const uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();
  uint32_t i = 0U;

  while ((i < 3U) && ((pclk2 / options[i].divider) > ADC_MAX_CLOCK_HZ))
  {
    i++;
  }

  clock.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  clock.AdcClockSelection = options[i].setting;

  if (HAL_RCCEx_PeriphCLKConfig(&clock) != HAL_OK)
  {
    Error_Handler();
  }
}

static bool adc_read_average(uint32_t *average)
{
  uint32_t sum = 0U;

  for (uint32_t i = 0U; i < SAMPLES_PER_MEASUREMENT; i++)
  {
    if ((HAL_ADC_Start(&hadc1) != HAL_OK) ||
        (HAL_ADC_PollForConversion(&hadc1, CONVERSION_TIMEOUT_MS) != HAL_OK))
    {
      (void)HAL_ADC_Stop(&hadc1);
      return false;
    }
    sum += HAL_ADC_GetValue(&hadc1);
  }
  (void)HAL_ADC_Stop(&hadc1);

  *average = (sum + (SAMPLES_PER_MEASUREMENT / 2U)) / SAMPLES_PER_MEASUREMENT;
  return true;
}

static void measure(void)
{
  uint32_t adc_raw;
  int32_t celsius_x10;
  char measured_text[12];
  char filtered_text[12];

  if (!adc_read_average(&adc_raw))
  {
    if (config_get()->log_level >= LOG_INFO)
    {
      serial_write("Temperature: ADC error\r\n");
    }
    return;
  }

  celsius_x10 = temperature_adc_to_celsius_x10(adc_raw);

  if (!temperature.valid)
  {
    temperature.filtered_x10 = celsius_x10;
    temperature.valid = true;
  }
  else
  {
    temperature.filtered_x10 += (celsius_x10 - temperature.filtered_x10) / FILTER_DIVIDER;
  }

  if (config_get()->log_level >= LOG_DEBUG)
  {
    temperature_format(celsius_x10, measured_text, sizeof(measured_text));
    temperature_format(temperature.filtered_x10, filtered_text, sizeof(filtered_text));
    serial_printf("Temperature: ADC %lu -> %s C, filtered %s C (before offset)\r\n",
                  (unsigned long)adc_raw, measured_text, filtered_text);
  }
}
