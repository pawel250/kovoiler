/**
  * @file    watchdog.h
  * @brief   Independent watchdog (IWDG): resets the MCU if the main loop stops running.
  */
#ifndef WATCHDOG_H
#define WATCHDOG_H

/**
  * Start the watchdog (about 2 s). Once started it cannot be stopped until reset.
  * In Debug builds it is frozen while the core is halted by the debugger.
  */
void watchdog_init(void);

/** Call from the main loop. */
void watchdog_refresh(void);

/** Name of the cause of the last reset ("watchdog", "power-on", ...); clears the flags. */
const char *watchdog_reset_cause(void);

#endif /* WATCHDOG_H */
