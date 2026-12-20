/**
  * @file    bm77.h
  * @brief   Microchip BM77 Bluetooth module (SPP + BLE) on UART5.
  *
  * Wiring (BM77SPP03MC2 pin numbers):
  *   BM77 pin 20 RXD  <- PC12 UART5_TX
  *   BM77 pin 21 TXD  -> PD2  UART5_RX
 *   BM77 pin 19 RST_N <- PA0 (active low, push-pull output)
 *   BM77 pin 16 P20   <- PC0 (high = normal mode, low + reset = write EEPROM / test mode)
 *   P24 and EAN are not connected: internal pull-up (P24 high) and pull-down (EAN low).
  *
  * The module is used as delivered: in "auto pattern" it is a transparent pipe
  * (whatever the phone sends over SPP/BLE comes out on TXD and the other way round).
  * In "manual pattern" the MCU talks to it with packets AA <len_hi> <len_lo> <opcode> <params> <chk>.
  * Both can be tested from the console, see the "bt" command in console.c.
  */
#ifndef BM77_H
#define BM77_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BM77_DEFAULT_BAUD  115200U

typedef enum
{
  BM77_MODE_NORMAL,   /* P20 high: application, SPP/BLE */
  BM77_MODE_EEPROM    /* P20 low: write EEPROM / test mode (Microchip config tool) */
} bm77_mode_t;

typedef struct
{
  uint32_t nominal_baud;   /* baud as named by Microchip (e.g. 115200) */
  uint32_t actual_baud;    /* what the BM77 really sends (e.g. 117647), UART5 is set to this */
  uint32_t rx_bytes;
  uint32_t tx_bytes;
  uint32_t rx_dropped;     /* ring buffer full */
  uint32_t rx_errors;      /* overrun, framing or noise error */
  uint32_t packets;        /* complete AA... packets with good checksum */
  uint32_t bad_checksums;
  bool     monitor;
  bool     bridge;
  bm77_mode_t mode;
} bm77_status_t;

void bm77_init(void);

/** Call from the main loop: passes received bytes to app_link.c, prints them (monitor / bridge). */
void bm77_poll(uint32_t now);

/** Reset the module (RST_N low 10 ms) and start it in the given mode. Blocks about 10 ms. */
void bm77_reset(bm77_mode_t mode);

/** Change the UART5 baud rate. Returns false if the rate is not one the BM77 supports. */
bool bm77_set_baud(uint32_t nominal_baud);

/** Send raw bytes (blocking). */
void bm77_send(const uint8_t *data, size_t length);

/** Send a manual-pattern command: AA, length, opcode, params, checksum. */
void bm77_send_command(uint8_t opcode, const uint8_t *params, size_t param_length);

/** Print received data on the console (hex + text, AA packets decoded). */
void bm77_set_monitor(bool on);

/** Bridge: console keys go to the BM77, BM77 data goes to the console as text. */
void bm77_set_bridge(bool on);
bool bm77_bridge_active(void);

void bm77_get_status(bm77_status_t *status);

#endif /* BM77_H */
