/**
  * @file    temperature.h
  * @brief   Temperature from the internal sensor of the STM32 (ADC1, channel 16).
  *
  * The sensor measures the silicon, not the air, and its offset differs between
  * chips by up to about +-20 C. Calibrate once against a thermometer with
  * "set temp_offset_c <value>" and "save".
  */
#ifndef TEMPERATURE_H
#define TEMPERATURE_H

#include <stdbool.h>
#include <stdint.h>

/** Initialise and calibrate the ADC and take the first measurement. */
void temperature_init(void);

/** Call from the main loop: measures every temp_period_ms (config). */
void temperature_poll(uint32_t now_ms);

/**
  * Last filtered temperature in tenths of a degree C (e.g. 215 = 21.5 C),
  * temp_offset_c already applied.
  * @retval true if a measurement is available
  */
bool temperature_get(int32_t *celsius_x10);

/**
  * Bench test: temperature_get() returns celsius_x10 instead of the sensor value
  * (temp_offset_c is not applied). Not saved; cleared by temperature_simulate_off() or reset.
  */
void temperature_simulate(int32_t celsius_x10);
void temperature_simulate_off(void);
bool temperature_is_simulated(void);

/** Text like "-3.5" or "21.0" for a value in tenths of a degree. */
void temperature_format(int32_t celsius_x10, char *buffer, uint32_t size);

/** Conversion of an averaged 12-bit ADC reading to tenths of a degree C (no offset). */
int32_t temperature_adc_to_celsius_x10(uint32_t adc_raw);

#endif /* TEMPERATURE_H */
