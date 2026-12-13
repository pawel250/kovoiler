/**
  * @file    console.h
  * @brief   Text commands on the serial console.
  *
  *   help                  list of commands
  *   get                   all parameters with range and unit
  *   get <name>            one parameter
  *   set <name> <value>    change a parameter (active at once, not saved)
  *   save                  store parameters in flash
  *   defaults              restore default parameters (not saved)
  *   status                speed, temperature, oiler, valve, OBD counters, CAN state
  *   prime <ms>            open the valve for <ms> (test, filling the oil line)
  */
#ifndef CONSOLE_H
#define CONSOLE_H

void console_init(void);

/** Call from the main loop: processes received characters and runs complete commands. */
void console_poll(void);

#endif /* CONSOLE_H */
