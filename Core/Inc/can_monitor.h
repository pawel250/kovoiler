/**
  * @file    can_monitor.h
  * @brief   CAN monitor (sniffer): listens to the motorcycle bus without sending anything
  *          and helps to find which frame/bit changes when a handlebar button is pressed.
  *
  * Console commands (console.c):
  *   can                 status: mode, frames/s, number of IDs, lost frames
  *   can on              listen-only mode, OBD stopped (the oiler pauses: no speed)
  *   can off             back to normal mode, OBD running again
  *   can ids             table of all IDs seen: DLC, count, period, last data, noise mask
  *   can clear           forget all IDs and noise masks
  *   can learn [s]       for s seconds (default 5) mark the bits that change by themselves
  *                       (counters, RPM, checksums) as noise; do not touch anything meanwhile
  *   can watch [id]      print only changes in bits that are not noise, and new IDs
  *   can dump [id]       print every frame in candump log format (for a file on the PC)
  * ids/learn/watch/dump switch the monitor on if it is off.
  * learn, watch and dump run until any key is pressed (learn also stops by itself).
  *
  * Procedure: ignition on, "can learn", then "can watch" and press one button at a time.
  */
#ifndef CAN_MONITOR_H
#define CAN_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#define CAN_MONITOR_ANY_ID  0xFFFFFFFFU   /* no ID filter for watch/dump */

typedef struct
{
  bool     active;            /* listen-only mode on */
  uint32_t ids;               /* different IDs in the table */
  bool     table_full;        /* an ID was not stored */
  uint32_t frames_per_s;      /* over the last full second */
  bool     learned;           /* "can learn" was run since the last clear */
} can_monitor_status_t;

/** Switch listen-only mode on (OBD stopped) or off (OBD restarted). */
void can_monitor_start(void);
void can_monitor_stop(void);
bool can_monitor_is_active(void);

void can_monitor_clear(void);
void can_monitor_print_ids(void);

/** Start a learn period; the end is reported on the console. */
void can_monitor_learn(uint32_t seconds);

/** Start printing changes / all frames; id = CAN_MONITOR_ANY_ID or one ID. */
void can_monitor_watch(uint32_t id);
void can_monitor_dump(uint32_t id);

/** True while learn/watch/dump runs; the console then stops it on any key. */
bool can_monitor_is_busy(void);

/** Stop learn/watch/dump (listen-only mode stays on). */
void can_monitor_stop_output(void);

void can_monitor_get_status(can_monitor_status_t *status);

/** Call from the main loop: takes the received frames when the monitor is active. */
void can_monitor_poll(uint32_t now_ms);

#endif /* CAN_MONITOR_H */
