/**
  * @file    can_bus.h
  * @brief   CAN2 driver (PB12 RX, PB13 TX), 500 kbit/s, standard 11-bit IDs only.
  */
#ifndef CAN_BUS_H
#define CAN_BUS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  uint16_t id;        /* 11-bit standard identifier */
  uint8_t  length;    /* number of data bytes, 0..8 */
  uint8_t  data[8];
} can_frame_t;

/**
  * Initialise and start CAN2.
  * Only standard data frames with (id & accept_mask) == (accept_id & accept_mask) are received.
  */
void can_bus_init(uint16_t accept_id, uint16_t accept_mask);

/** Queue a frame for transmission. Returns false if all TX mailboxes are busy. */
bool can_bus_send(const can_frame_t *frame);

/** Take one received frame from the RX FIFO. Returns false if there is none. */
bool can_bus_receive(can_frame_t *frame);

#endif /* CAN_BUS_H */
