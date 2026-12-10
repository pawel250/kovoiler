/**
  * @file    serial.h
  * @brief   Console on UART4 (PC10 TX, PC11 RX), 115200 8N1.
  */
#ifndef SERIAL_H
#define SERIAL_H

#include "stm32f1xx_hal.h"

void serial_init(void);

/** Send a plain string (blocking). */
void serial_write(const char *text);

/** printf-style output (blocking), output longer than 127 characters is truncated. */
void serial_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif /* SERIAL_H */
