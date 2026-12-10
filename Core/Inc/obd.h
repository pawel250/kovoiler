/**
  * @file    obd.h
  * @brief   Vehicle speed from OBD-II (service 01, PID 0x0D) over CAN.
  */
#ifndef OBD_H
#define OBD_H

#include <stdbool.h>
#include <stdint.h>

void obd_init(void);

/** Call regularly from the main loop: sends requests, handles responses and timeouts. */
void obd_poll(uint32_t now_ms);

/**
  * Last received speed.
  * @param  speed_kmh  output, may be NULL
  * @param  age_ms     output: time since that response, may be NULL
  * @retval true if a speed was ever received
  */
bool obd_get_speed(uint8_t *speed_kmh, uint32_t *age_ms);

#endif /* OBD_H */
