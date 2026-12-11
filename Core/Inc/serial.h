/**
  * @file    serial.h
  * @brief   UART4 (PC10 TX, PC11 RX), 115200 8N1.
  *          TX is blocking, RX is interrupt driven into a ring buffer.
  */
#ifndef SERIAL_H
#define SERIAL_H

#include <stdbool.h>
#include "stm32f1xx_hal.h"

void serial_init(void);

/** Send a plain string (blocking). */
void serial_write(const char *text);

/** printf-style output (blocking); output longer than 127 characters is truncated. */
void serial_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Take one received character. Returns false if nothing was received. */
bool serial_read_char(char *c);

#endif /* SERIAL_H */
