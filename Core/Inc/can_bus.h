/**
  * @file    can_bus.h
  * @brief   CAN2 driver (PB12 RX, PB13 TX), 500 kbit/s.
  *
  * Two modes:
  *   normal       - OBD: sends requests, receives standard data frames that pass the filter
  *                  given to can_bus_init()
  *   listen-only  - CAN monitor: bxCAN silent mode, receives every frame (standard and
  *                  extended, data and remote), sends nothing, not even ACK or error frames,
  *                  so it cannot disturb the motorcycle
  */
#ifndef CAN_BUS_H
#define CAN_BUS_H

#include <stdbool.h>
#include <stdint.h>

#define CAN_BUS_MAX_EXTRA_IDS  4U

typedef struct
{
  uint32_t id;          /* 11-bit standard or 29-bit extended identifier */
  bool     extended;    /* 29-bit identifier */
  bool     remote;      /* remote frame (RTR), no data */
  uint8_t  length;      /* DLC, number of data bytes 0..8 */
  uint8_t  data[8];
  uint32_t time_ms;     /* HAL_GetTick() at reception */
} can_frame_t;

typedef struct
{
  uint8_t  tx_error_count;    /* TEC from the controller */
  uint8_t  rx_error_count;    /* REC from the controller */
  bool     error_passive;
  bool     bus_off;
  bool     listen_only;
  uint32_t rx_frames;         /* frames received since power-up */
  uint32_t rx_frames_lost;    /* software queue was full */
  uint32_t rx_fifo_overruns;  /* hardware FIFO was full (frames lost before the interrupt ran) */
} can_bus_status_t;

/**
  * Initialise and start CAN2 in normal mode.
  * Received in normal mode: standard data frames with (id & accept_mask) == (accept_id & accept_mask),
  * and standard data frames whose ID is in extra_ids (at most CAN_BUS_MAX_EXTRA_IDS,
  * e.g. broadcast frames of the motorcycle that are read without asking).
  */
void can_bus_init(uint16_t accept_id, uint16_t accept_mask,
                  const uint16_t *extra_ids, uint32_t extra_count);

/**
  * Switch between normal mode (filter from can_bus_init) and listen-only mode (all frames).
  * Frames waiting in the receive queue and in the TX mailboxes are dropped.
  */
void can_bus_set_listen_only(bool listen_only);

bool can_bus_is_listen_only(void);

/** Queue a frame for transmission. Returns false if all TX mailboxes are busy or in listen-only mode. */
bool can_bus_send(const can_frame_t *frame);

/** Cancel frames that are still waiting to be sent (e.g. nobody acknowledges them). */
void can_bus_abort_pending(void);

/** Take one received frame. Returns false if there is none. */
bool can_bus_receive(can_frame_t *frame);

void can_bus_get_status(can_bus_status_t *status);

#endif /* CAN_BUS_H */
