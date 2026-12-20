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
  *   status                speed, temperature, battery, odometer, oiler, valve, OBD counters, CAN state
  *   prime <ms>            open the valve for <ms> (test, filling the oil line)
  *   sim                   show simulation state
  *   sim speed <km/h|off>  bench test: force the speed (not saved)
  *   sim temp <C|off>      bench test: force the temperature (not saved)
  *   sim off               back to real readings
  *   obd <pid>             ask one OBD-II PID of service 01 (hex), e.g. obd 0 lists supported PIDs
  *   obd fuel              rpm, load, MAP, throttle, ignition, lambda, fuel trims, coolant
  *   obd fuel_start <s>    the same every s seconds, any key stops
  *   can ...               CAN monitor, see can_monitor.h
  *   bt                    BM77 Bluetooth on UART5: status
  *   bt reset [eeprom]     reset the module (PA0), normal or write EEPROM mode (PC0 = P20)
  *   bt baud <rate>        UART5 baud (BM77 nominal rate, default 115200)
  *   bt send <text>        send text + CR LF to the module
  *   bt hex <bytes>        send raw hex bytes
  *   bt cmd <op> [params]  manual-pattern packet (AA, length, checksum added)
  *   bt info               Read Local Information (bt cmd 01)
  *   bt mon on|off         print what the module sends (off by default)
  *   bt bridge             console <-> BM77 pass-through, Ctrl+X ends
  */
#ifndef CONSOLE_H
#define CONSOLE_H

void console_init(void);

/** Call from the main loop: processes received characters and runs complete commands. */
void console_poll(void);

/** Print the prompt (e.g. after a CAN monitor learn period ends) and start a new line. */
void console_prompt(void);

#endif /* CONSOLE_H */
