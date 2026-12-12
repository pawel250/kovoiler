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

typedef struct
{
  uint8_t  tx_error_count;    /* TEC from the controller */
  uint8_t  rx_error_count;    /* REC from the controller */
  bool     error_passive;
  bool     bus_off;
  uint32_t rx_frames_lost;    /* software queue was full */
} can_bus_status_t;

/**
  * Initialise and start CAN2.
  * Only standard data frames with (id & accept_mask) == (accept_id & accept_mask) are received.
  */
void can_bus_init(uint16_t accept_id, uint16_t accept_mask);

/** Queue a frame for transmission. Returns false if all TX mailboxes are busy. */
bool can_bus_send(const can_frame_t *frame);

/** Cancel frames that are still waiting to be sent (e.g. nobody acknowledges them). */
void can_bus_abort_pending(void);

/** Take one received frame. Returns false if there is none. */
bool can_bus_receive(can_frame_t *frame);

void can_bus_get_status(can_bus_status_t *status);

#endif /* CAN_BUS_H */
