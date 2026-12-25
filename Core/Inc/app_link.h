/**
  * @file    app_link.h
  * @brief   Line protocol for the phone app over the BM77 (UART5, SPP transparent mode).
  *
  * Every line ends with CR, LF or CR LF; answers end with CR LF.
  * Commands are not case sensitive, parameter names are as in config.c.
  *
  *   HELLO                      -> HELLO kovoiler <protocol> <build date>
  *   PARAMS                     -> PRM <name> <value> <min> <max> <default> <unit|->  (one per parameter)
  *                                 END PARAMS <saved 0|1>
  *   SET <name> <value>         -> OK SET <name> <value>  | ERR SET <reason>
  *   SAVE                       -> OK SAVE                | ERR SAVE <reason>
  *   DEFAULTS                   -> OK DEFAULTS  (not saved; ask PARAMS again)
  *   STATUS                     -> STA key=value ...  ("-" = no reading), see app_link.c
  *   OBD <pid,pid,...> <ms>     -> OK OBD <count> <ms>, then for every answer:
  *                                 PID <pid> <data bytes hex>   positive response
  *                                 PID <pid> NR                 no response
  *                                 PID <pid> NEG <reason>       refused by the ECU
  *                                 PIDs hex (max 16), <ms> 0 = ask once, else 500 .. 60000
  *   OBD STOP                   -> OK OBD STOP
  *   PUMP <count>               -> OK PUMP <count>        | ERR PUMP <reason>   (strokes, max 250)
  *   PUMP STOP                  -> OK PUMP STOP
  *   SIM SPEED <km/h|OFF>       -> OK SIM <speed on|off> <temp on|off>
  *   SIM TEMP <C|OFF>
  *   SIM OFF
  *   anything else              -> ERR <command> unknown
  *
  * Protocol 2 replaced PRIME <ms> (one long valve opening) with PUMP <count>; the new name
  * keeps an old app from asking for hundreds of strokes.
  *
  * Safety: a repeating OBD list started by the app is stopped when no line arrives
  * for APP_LINK_TIMEOUT_MS (the app sends STATUS every second, so this means the
  * phone is gone). The oiler itself never depends on the app.
  */
#ifndef APP_LINK_H
#define APP_LINK_H

#include <stdint.h>

#define APP_LINK_PROTOCOL     2
#define APP_LINK_TIMEOUT_MS   10000U

/** A byte received from the BM77 (called by bm77_poll()). */
void app_link_rx_byte(uint8_t byte);

/** Call from the main loop: link timeout. */
void app_link_poll(uint32_t now_ms);

#endif /* APP_LINK_H */
