/**
  * @file    obd.h
  * @brief   Vehicle speed from OBD-II (service 01, PID 0x0D) over CAN.
  */
#ifndef OBD_H
#define OBD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  uint32_t requests;      /* speed requests sent */
  uint32_t responses;     /* valid speed responses received */
  uint32_t timeouts;      /* requests without a response */
  uint32_t send_errors;   /* request could not be queued */
} obd_stats_t;

/** Initialise CAN and start TIM6, which paces the speed requests (config speed_poll_ms). */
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

void obd_get_stats(obd_stats_t *stats);

/**
  * Stop / restart the speed requests, used by the CAN monitor (listen-only mode cannot send).
  * While suspended obd_poll() does nothing and leaves received frames in the CAN queue,
  * the speed gets old and the oiler pauses.
  */
/**
  * Ask PIDs of service 01 (current data) once, one after another (at most 16);
  * the answers are printed on the console (hex bytes if raw, plus a decoded value for the
  * supported-PID maps 00/20/40/... and known PIDs such as temperatures, load, lambda).
  * Returns false while the CAN monitor is on.
  */
bool obd_query_pids(const uint8_t *pids, uint32_t count, bool raw);

/**
  * Ask the PIDs (values only) every period_ms until obd_repeat_stop(); each round starts
  * with a "--- <time> s ---" line. Returns false while the CAN monitor is on.
  */
bool obd_repeat_start(const uint8_t *pids, uint32_t count, uint32_t period_ms);
void obd_repeat_stop(void);
bool obd_is_repeating(void);

void obd_suspend(void);
void obd_resume(void);

/**
  * Bench test: obd_get_speed() returns speed_kmh (always fresh) instead of the CAN value.
  * Requests on CAN keep running. Not saved; cleared by obd_simulate_speed_off() or reset.
  */
void obd_simulate_speed(uint8_t speed_kmh);
void obd_simulate_speed_off(void);
bool obd_speed_is_simulated(void);

#endif /* OBD_H */
