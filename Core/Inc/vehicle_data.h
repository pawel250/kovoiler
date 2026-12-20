/**
  * @file    vehicle_data.h
  * @brief   Values read from broadcast CAN frames of the Kove 800X (nothing is sent).
  *
  * The frames are manufacturer specific (not OBD-II), found with the CAN monitor,
  * see kove800x-can-map.md:
  *   0x103 byte 0          battery voltage in 0.1 V (13.1 V measured 13.26 V,
  *                         13.8 V measured 13.82 V; drops when the horn sounds)
  *   0x351 bytes 0..2      odometer: 24-bit big endian value / 64 = km
  *                         (0x062340 = 402240 / 64 = 6285 km, matched the dashboard;
  *                         the meaning of the low 6 bits is not confirmed yet)
  */
#ifndef VEHICLE_DATA_H
#define VEHICLE_DATA_H

#include <stdbool.h>
#include <stdint.h>
#include "can_bus.h"

#define VEHICLE_ID_VOLTAGE    0x103U
#define VEHICLE_ID_ODOMETER   0x351U

/** IDs to receive in normal mode, for can_bus_init(). */
extern const uint16_t vehicle_data_ids[];
extern const uint32_t vehicle_data_id_count;

/** Feed a received frame; frames with other IDs are ignored. */
void vehicle_data_handle_frame(const can_frame_t *frame);

/**
  * Battery voltage in 0.1 V.
  * @retval true if a frame arrived within the last second
  */
bool vehicle_data_get_voltage(uint32_t *volts_x10);

/**
  * Odometer.
  * @param  km   whole kilometres
  * @param  raw  the 24-bit value from the frame (for checking the scale), may be NULL
  * @retval true if a frame arrived within the last 3 seconds
  */
bool vehicle_data_get_odometer(uint32_t *km, uint32_t *raw);

#endif /* VEHICLE_DATA_H */
