/**
  * @file    console.c
  * @brief   Text commands on the serial console. See console.h for the list.
  *
  * Characters are echoed. Enter (CR or LF) runs the line, Backspace deletes.
  */
#include "console.h"
#include "bm77.h"
#include "can_bus.h"
#include "can_monitor.h"
#include "config.h"
#include "obd.h"
#include "oiler.h"
#include "serial.h"
#include "temperature.h"
#include "valve.h"
#include "vehicle_data.h"
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX_LENGTH   64U
#define MAX_ARGS          4U
#define PROMPT            "> "

#define CHAR_BACKSPACE    '\b'
#define CHAR_DELETE       0x7F
#define CHAR_CTRL_X       0x18   /* ends "bt bridge" */

typedef struct
{
  const char *name;
  const char *usage;
  void (*handler)(int argc, char *argv[]);
} command_t;

static void cmd_help(int argc, char *argv[]);
static void cmd_get(int argc, char *argv[]);
static void cmd_set(int argc, char *argv[]);
static void cmd_save(int argc, char *argv[]);
static void cmd_defaults(int argc, char *argv[]);
static void cmd_status(int argc, char *argv[]);
static void cmd_pump(int argc, char *argv[]);
static void cmd_sim(int argc, char *argv[]);
static void cmd_can(int argc, char *argv[]);
static void cmd_obd(int argc, char *argv[]);
static void cmd_bt(int argc, char *argv[]);

static const command_t commands[] =
{
  { "help",     "help                  this list",                       cmd_help     },
  { "get",      "get [name]            show one or all parameters",      cmd_get      },
  { "set",      "set <name> <value>    change a parameter",              cmd_set      },
  { "save",     "save                  store parameters in flash",       cmd_save     },
  { "defaults", "defaults              restore default parameters",      cmd_defaults },
  { "status",   "status                current readings",                cmd_status   },
  { "pump",     "pump <count>|stop     pump strokes (filling the oil line, calibration)", cmd_pump     },
  { "sim",      "sim <speed|temp> <v|off>  force a reading (bench test)",  cmd_sim      },
  { "obd",      "obd <pid>|fuel|fuel_start <s>  OBD-II PID (hex) or engine/fuel set (every s)", cmd_obd },
  { "can",      "can [on|off|ids|clear|learn [s]|watch [id]|dump [id]]  CAN monitor", cmd_can },
  { "bt",       "bt [reset [eeprom]|baud <r>|send <text>|hex <bytes>|cmd <op> [params]|info|mon on|off|bridge]  BM77 Bluetooth", cmd_bt },
};

#define COMMAND_COUNT  (sizeof(commands) / sizeof(commands[0]))

static char     line[LINE_MAX_LENGTH];
static char     raw_line[LINE_MAX_LENGTH];   /* the line before it was split, for "bt send/hex/cmd" */
static uint32_t line_length;
static char     previous_char;

static void handle_char(char c);
static void execute_line(char *text);
static int  split_arguments(char *text, char *argv[], int max_args);
static bool parse_int(const char *text, int32_t *value);
static bool parse_can_id(const char *text, uint32_t *key);
static void print_param(const config_param_t *param);
static const char *text_after_words(int words);
static int  parse_hex_bytes(const char *text, uint8_t *out, int max);

void console_init(void)
{
  line_length = 0U;
  previous_char = '\0';
  serial_write("Type 'help' for commands\r\n" PROMPT);
}

void console_poll(void)
{
  char c;

  while (serial_read_char(&c))
  {
    if (bm77_bridge_active())
    {
      if (c == CHAR_CTRL_X)
      {
        bm77_set_bridge(false);
        serial_write("\r\nBridge closed\r\n");
        console_prompt();
      }
      else
      {
        bm77_send((const uint8_t *)&c, 1U);
      }
      continue;
    }
    if (can_monitor_is_busy() || obd_is_repeating())
    {
      /* any key stops learn/watch/dump/fuel_start; the key itself is not a command */
      can_monitor_stop_output();
      obd_repeat_stop();
      serial_write("\r\nStopped\r\n");
      console_prompt();
      continue;
    }
    handle_char(c);
  }
}

void console_prompt(void)
{
  line_length = 0U;
  serial_write(PROMPT);
}

static void handle_char(char c)
{
  const bool lf_after_cr = (c == '\n') && (previous_char == '\r');

  previous_char = c;

  if ((c == '\r') || (c == '\n'))
  {
    if (lf_after_cr)
    {
      return;   /* terminal sent CR LF: the line was already run on CR */
    }
    serial_write("\r\n");
    line[line_length] = '\0';
    execute_line(line);
    line_length = 0U;
    if (!can_monitor_is_busy() && !obd_is_repeating() && !bm77_bridge_active())
    {
      serial_write(PROMPT);   /* otherwise printed when learn/watch/dump/fuel_start ends */
    }
  }
  else if ((c == CHAR_BACKSPACE) || (c == CHAR_DELETE))
  {
    if (line_length > 0U)
    {
      line_length--;
      serial_write("\b \b");
    }
  }
  else if ((c >= ' ') && (c <= '~') && (line_length < (LINE_MAX_LENGTH - 1U)))
  {
    const char echo[2] = { c, '\0' };

    line[line_length++] = c;
    serial_write(echo);
  }
  else
  {
    /* control character or line full: ignore */
  }
}

static void execute_line(char *text)
{
  char *argv[MAX_ARGS];
  int argc;

  (void)strncpy(raw_line, text, sizeof(raw_line) - 1U);
  raw_line[sizeof(raw_line) - 1U] = '\0';
  argc = split_arguments(text, argv, (int)MAX_ARGS);

  if (argc == 0)
  {
    return;
  }

  for (size_t i = 0U; i < COMMAND_COUNT; i++)
  {
    if (strcmp(argv[0], commands[i].name) == 0)
    {
      commands[i].handler(argc, argv);
      return;
    }
  }

  serial_printf("Unknown command '%s', type 'help'\r\n", argv[0]);
}

/* Split the line in place at spaces/tabs. Returns the number of words (at most max_args). */
static int split_arguments(char *text, char *argv[], int max_args)
{
  int argc = 0;
  char *word = strtok(text, " \t");

  while ((word != NULL) && (argc < max_args))
  {
    argv[argc++] = word;
    word = strtok(NULL, " \t");
  }
  return argc;
}

/*
 * CAN ID in hex, with or without 0x. Above 0x7FF it is taken as a 29-bit extended ID.
 * The result is the monitor key (see can_monitor.c: extended IDs have bit 31 set).
 */
static bool parse_can_id(const char *text, uint32_t *key)
{
  char *end;
  unsigned long number;

  errno = 0;
  number = strtoul(text, &end, 16);

  if ((end == text) || (*end != '\0') || (errno == ERANGE) || (number > 0x1FFFFFFFUL) || (text[0] == '-'))
  {
    return false;
  }

  *key = (number > 0x7FFUL) ? ((uint32_t)number | 0x80000000U) : (uint32_t)number;
  return true;
}

/* Whole decimal number, optionally negative, that fits in int32_t. */
static bool parse_int(const char *text, int32_t *value)
{
  char *end;
  long number;

  errno = 0;
  number = strtol(text, &end, 10);

  if ((end == text) || (*end != '\0') || (errno == ERANGE) ||
      (number < INT32_MIN) || (number > INT32_MAX))
  {
    return false;
  }

  *value = (int32_t)number;
  return true;
}

static void print_param(const config_param_t *param)
{
  int32_t value = 0;

  (void)config_get_param(param->name, &value);
  serial_printf("%-16s = %ld %s  [%ld .. %ld]\r\n", param->name, (long)value, param->unit,
                (long)param->min, (long)param->max);
}

static void cmd_help(int argc, char *argv[])
{
  (void)argc;
  (void)argv;

  for (size_t i = 0U; i < COMMAND_COUNT; i++)
  {
    serial_printf("  %s\r\n", commands[i].usage);
  }
}

static void cmd_get(int argc, char *argv[])
{
  if (argc == 1)
  {
    for (size_t i = 0U; i < config_param_count(); i++)
    {
      print_param(config_param_at(i));
    }
    return;
  }

  for (size_t i = 0U; i < config_param_count(); i++)
  {
    if (strcmp(config_param_at(i)->name, argv[1]) == 0)
    {
      print_param(config_param_at(i));
      return;
    }
  }

  serial_printf("Error: %s\r\n", config_status_text(CONFIG_UNKNOWN_PARAM));
}

static void cmd_set(int argc, char *argv[])
{
  int32_t value;
  config_status_t status;

  if (argc != 3)
  {
    serial_write("Usage: set <name> <value>\r\n");
    return;
  }
  if (!parse_int(argv[2], &value))
  {
    serial_printf("Error: '%s' is not a whole number\r\n", argv[2]);
    return;
  }

  status = config_set_param(argv[1], value);
  if (status != CONFIG_OK)
  {
    serial_printf("Error: %s\r\n", config_status_text(status));
    return;
  }

  serial_printf("%s = %ld (use 'save' to keep after reset)\r\n", argv[1], (long)value);
}

static void cmd_save(int argc, char *argv[])
{
  (void)argc;
  (void)argv;

  const config_status_t status = config_save();
  serial_printf("%s\r\n", (status == CONFIG_OK) ? "Saved" : config_status_text(status));
}

static void cmd_defaults(int argc, char *argv[])
{
  (void)argc;
  (void)argv;

  config_set_defaults();
  serial_write("Defaults restored (use 'save' to keep after reset)\r\n");
}

static void cmd_status(int argc, char *argv[])
{
  uint8_t speed_kmh;
  uint32_t age_ms;
  obd_stats_t obd_stats;
  can_bus_status_t can;
  int32_t celsius_x10;
  char temperature_text[12];
  oiler_status_t oiler_status;
  valve_stats_t valve_stats;
  uint32_t volts_x10;
  uint32_t odometer_km;
  uint32_t odometer_raw;
  uint32_t oil_used_ul;

  (void)argc;
  (void)argv;

  if (obd_get_speed(&speed_kmh, &age_ms))
  {
    if (obd_speed_is_simulated())
    {
      serial_printf("Speed: %u km/h (SIMULATED)\r\n", (unsigned int)speed_kmh);
    }
    else
    {
      serial_printf("Speed: %u km/h (%lu ms ago)\r\n", (unsigned int)speed_kmh, (unsigned long)age_ms);
    }
  }
  else
  {
    serial_write("Speed: no data\r\n");
  }

  if (temperature_get(&celsius_x10))
  {
    temperature_format(celsius_x10, temperature_text, sizeof(temperature_text));
    if (temperature_is_simulated())
    {
      serial_printf("Temp:  %s C (SIMULATED)\r\n", temperature_text);
    }
    else
    {
      serial_printf("Temp:  %s C (offset %ld C)\r\n", temperature_text, (long)config_get()->temp_offset_c);
    }
  }
  else
  {
    serial_write("Temp:  no data\r\n");
  }

  if (vehicle_data_get_voltage(&volts_x10))
  {
    serial_printf("Battery: %lu.%lu V (CAN 0x103)\r\n", (unsigned long)(volts_x10 / 10U),
                  (unsigned long)(volts_x10 % 10U));
  }
  else
  {
    serial_write("Battery: no data\r\n");
  }

  if (vehicle_data_get_odometer(&odometer_km, &odometer_raw))
  {
    serial_printf("Odometer: %lu km (CAN 0x351 raw 0x%06lX)\r\n", (unsigned long)odometer_km,
                  (unsigned long)odometer_raw);
  }
  else
  {
    serial_write("Odometer: no data\r\n");
  }

  oiler_get_status(&oiler_status);
  valve_get_stats(&valve_stats);
  oil_used_ul = oiler_oil_used_ul(config_get());
  serial_printf("Oiler: %lu / %lu m to next dose%s, doses %lu\r\n",
                (unsigned long)oiler_status.distance_m, (unsigned long)oiler_dose_distance_m(config_get()),
                oiler_status.speed_ok ? "" : " (no speed, paused)",
                (unsigned long)oiler_status.doses);
  serial_printf("Pump:  %s, strokes %lu, oil used %lu.%02lu ml since power-up, series left %lu\r\n",
                valve_is_open() ? "ON" : "off", (unsigned long)valve_stats.pulses,
                (unsigned long)(oil_used_ul / 1000U), (unsigned long)((oil_used_ul % 1000U) / 10U),
                (unsigned long)valve_stats.series_left);

  obd_get_stats(&obd_stats);
  serial_printf("OBD:   requests %lu, responses %lu, timeouts %lu, send errors %lu\r\n",
                (unsigned long)obd_stats.requests, (unsigned long)obd_stats.responses,
                (unsigned long)obd_stats.timeouts, (unsigned long)obd_stats.send_errors);

  can_bus_get_status(&can);
  serial_printf("CAN:   %s%s, TEC %u, REC %u, frames %lu, lost %lu, FIFO overruns %lu\r\n",
                can.bus_off ? "BUS-OFF" : (can.error_passive ? "error passive" : "error active"),
                can.listen_only ? ", LISTEN-ONLY (monitor)" : "",
                (unsigned int)can.tx_error_count, (unsigned int)can.rx_error_count,
                (unsigned long)can.rx_frames, (unsigned long)can.rx_frames_lost,
                (unsigned long)can.rx_fifo_overruns);
}

static void cmd_pump(int argc, char *argv[])
{
  int32_t count;

  if ((argc == 2) && (strcmp(argv[1], "stop") == 0))
  {
    valve_series_stop();
    serial_write("Pump stopped\r\n");
    return;
  }
  if ((argc != 2) || !parse_int(argv[1], &count))
  {
    serial_write("Usage: pump <count> | pump stop\r\n");
    return;
  }
  if ((count < 1) || (count > (int32_t)VALVE_MAX_SERIES))
  {
    serial_printf("Error: allowed 1 .. %u strokes\r\n", (unsigned int)VALVE_MAX_SERIES);
    return;
  }
  if (!valve_series_start((uint32_t)count))
  {
    serial_write("Error: pump is busy\r\n");
    return;
  }

  serial_printf("Pump: %ld strokes, %ld ms on / %ld ms off (\"pump stop\" ends)\r\n", (long)count,
                (long)config_get()->pulse_ms, (long)config_get()->pause_ms);
}

#define SIM_SPEED_MAX_KMH  255
#define SIM_TEMP_MIN_C     (-40)
#define SIM_TEMP_MAX_C     125

/*
 * sim                      show what is simulated
 * sim speed <km/h> | off   force the speed seen by the oiler
 * sim temp <C> | off       force the temperature seen by the oiler
 * sim off                  back to real readings
 */
static void cmd_sim(int argc, char *argv[])
{
  int32_t value;

  if ((argc == 2) && (strcmp(argv[1], "off") == 0))
  {
    obd_simulate_speed_off();
    temperature_simulate_off();
  }
  else if ((argc == 3) && (strcmp(argv[1], "speed") == 0))
  {
    if (strcmp(argv[2], "off") == 0)
    {
      obd_simulate_speed_off();
    }
    else if (parse_int(argv[2], &value) && (value >= 0) && (value <= SIM_SPEED_MAX_KMH))
    {
      obd_simulate_speed((uint8_t)value);
    }
    else
    {
      serial_printf("Error: speed 0 .. %d km/h or 'off'\r\n", SIM_SPEED_MAX_KMH);
      return;
    }
  }
  else if ((argc == 3) && (strcmp(argv[1], "temp") == 0))
  {
    if (strcmp(argv[2], "off") == 0)
    {
      temperature_simulate_off();
    }
    else if (parse_int(argv[2], &value) && (value >= SIM_TEMP_MIN_C) && (value <= SIM_TEMP_MAX_C))
    {
      temperature_simulate(value * 10);
    }
    else
    {
      serial_printf("Error: temperature %d .. %d C or 'off'\r\n", SIM_TEMP_MIN_C, SIM_TEMP_MAX_C);
      return;
    }
  }
  else if (argc != 1)
  {
    serial_write("Usage: sim | sim speed <km/h|off> | sim temp <C|off> | sim off\r\n");
    return;
  }

  serial_printf("Simulation: speed %s, temperature %s\r\n",
                obd_speed_is_simulated() ? "ON" : "off",
                temperature_is_simulated() ? "ON" : "off");
}

#define CAN_LEARN_DEFAULT_S  5
#define CAN_LEARN_MAX_S      60

/*
 * can                    monitor status
 * can on | off           listen-only monitor on / back to OBD
 * can ids                table of IDs
 * can clear              forget IDs and noise masks
 * can learn [s]          learn noise bits (default 5 s)
 * can watch [id]         print changes (all IDs or one, hex)
 * can dump [id]          print every frame, candump log format
 */
static void cmd_can(int argc, char *argv[])
{
  int32_t seconds = CAN_LEARN_DEFAULT_S;
  uint32_t key = CAN_MONITOR_ANY_ID;

  if (argc == 1)
  {
    can_monitor_status_t mon;
    can_bus_status_t can;

    can_monitor_get_status(&mon);
    can_bus_get_status(&can);
    serial_printf("Monitor: %s, %lu frames/s, %lu IDs%s, noise %s\r\n",
                  mon.active ? "ON (listen-only)" : "off",
                  (unsigned long)mon.frames_per_s, (unsigned long)mon.ids,
                  mon.table_full ? " (table full)" : "",
                  mon.learned ? "learned" : "not learned");
    serial_printf("CAN:     %s, REC %u, frames %lu, lost %lu, FIFO overruns %lu\r\n",
                  can.bus_off ? "BUS-OFF" : (can.error_passive ? "error passive" : "error active"),
                  (unsigned int)can.rx_error_count, (unsigned long)can.rx_frames,
                  (unsigned long)can.rx_frames_lost, (unsigned long)can.rx_fifo_overruns);
    return;
  }

  if ((argc == 2) && (strcmp(argv[1], "on") == 0))
  {
    can_monitor_start();
  }
  else if ((argc == 2) && (strcmp(argv[1], "off") == 0))
  {
    can_monitor_stop();
  }
  else if ((argc == 2) && (strcmp(argv[1], "ids") == 0))
  {
    can_monitor_print_ids();
  }
  else if ((argc == 2) && (strcmp(argv[1], "clear") == 0))
  {
    can_monitor_clear();
    serial_write("IDs and noise masks cleared\r\n");
  }
  else if (((argc == 2) || (argc == 3)) && (strcmp(argv[1], "learn") == 0))
  {
    if ((argc == 3) &&
        (!parse_int(argv[2], &seconds) || (seconds < 1) || (seconds > CAN_LEARN_MAX_S)))
    {
      serial_printf("Error: learn 1 .. %d s\r\n", CAN_LEARN_MAX_S);
      return;
    }
    can_monitor_learn((uint32_t)seconds);
  }
  else if (((argc == 2) || (argc == 3)) &&
           ((strcmp(argv[1], "watch") == 0) || (strcmp(argv[1], "dump") == 0)))
  {
    if ((argc == 3) && !parse_can_id(argv[2], &key))
    {
      serial_printf("Error: '%s' is not a CAN ID (hex, e.g. 2A0 or 0x18FF1234)\r\n", argv[2]);
      return;
    }
    if (strcmp(argv[1], "watch") == 0)
    {
      can_monitor_watch(key);
    }
    else
    {
      can_monitor_dump(key);
    }
  }
  else
  {
    serial_write("Usage: can [on|off|ids|clear|learn [s]|watch [id]|dump [id]]\r\n");
  }
}

/* "obd fuel": engine and mixture: rpm, load, manifold pressure, throttle, ignition,
 * commanded lambda, fuel trims, coolant temperature */
static const uint8_t obd_fuel_pids[] = { 0x0C, 0x04, 0x43, 0x0B, 0x11, 0x0E, 0x44, 0x06, 0x07, 0x05 };

#define OBD_REPEAT_MAX_S  3600

/*
 * obd <pid>            one request of service 01, PID in hex; the answer is printed by obd.c
 *                      obd 0 / 20 / 40 / 60 list the supported PIDs
 * obd fuel             the PIDs above, one after another
 * obd fuel_start <s>   the same every s seconds, any key stops
 */
static void cmd_obd(int argc, char *argv[])
{
  char *end;
  unsigned long pid;
  uint8_t single;
  const uint8_t *pids = &single;
  uint32_t count = 1U;

  if ((argc == 3) && (strcmp(argv[1], "fuel_start") == 0))
  {
    int32_t seconds;

    if (!parse_int(argv[2], &seconds) || (seconds < 1) || (seconds > OBD_REPEAT_MAX_S))
    {
      serial_printf("Error: interval 1 .. %d s\r\n", OBD_REPEAT_MAX_S);
      return;
    }
    if (!obd_repeat_start(obd_fuel_pids, sizeof(obd_fuel_pids), (uint32_t)seconds * 1000U))
    {
      serial_write("Error: CAN monitor is on (listen-only), use 'can off' first\r\n");
      return;
    }
    serial_printf("Engine/fuel values every %ld s (any key stops)\r\n", (long)seconds);
    return;
  }

  if (argc != 2)
  {
    serial_write("Usage: obd <pid> | obd fuel | obd fuel_start <s>  (pid hex, e.g. obd 0, obd 5)\r\n");
    return;
  }

  if (strcmp(argv[1], "fuel") == 0)
  {
    pids = obd_fuel_pids;
    count = sizeof(obd_fuel_pids);
  }
  else
  {
    errno = 0;
    pid = strtoul(argv[1], &end, 16);
    if ((end == argv[1]) || (*end != '\0') || (errno == ERANGE) || (pid > 0xFFUL) || (argv[1][0] == '-'))
    {
      serial_printf("Error: '%s' is not a PID 00..FF (hex) or 'fuel'\r\n", argv[1]);
      return;
    }
    single = (uint8_t)pid;
  }

  if (!obd_query_pids(pids, count, count == 1U))
  {
    serial_write("Error: CAN monitor is on (listen-only), use 'can off' first\r\n");
    return;
  }
  if (count == 1U)
  {
    serial_printf("Asking PID %02X...\r\n", (unsigned int)single);
  }
  else
  {
    serial_printf("Asking %lu PIDs...\r\n", (unsigned long)count);
  }
}

/* Text of the raw command line after the first <words> words (spaces/tabs skipped), "" if none. */
static const char *text_after_words(int words)
{
  const char *p = raw_line;

  for (int i = 0; i < words; i++)
  {
    while ((*p == ' ') || (*p == '\t'))
    {
      p++;
    }
    while ((*p != '\0') && (*p != ' ') && (*p != '\t'))
    {
      p++;
    }
  }
  while ((*p == ' ') || (*p == '\t'))
  {
    p++;
  }
  return p;
}

/* Hex bytes separated by spaces ("AA 00 01 01 FE" or "aa0001"). Returns the count or -1 on error. */
static int parse_hex_bytes(const char *text, uint8_t *out, int max)
{
  int count = 0;

  while (*text != '\0')
  {
    if ((*text == ' ') || (*text == '\t'))
    {
      text++;
      continue;
    }
    if (!isxdigit((unsigned char)text[0]) || !isxdigit((unsigned char)text[1]) || (count >= max))
    {
      return -1;
    }
    const char pair[3] = { text[0], text[1], '\0' };
    out[count++] = (uint8_t)strtoul(pair, NULL, 16);
    text += 2;
  }
  return count;
}

#define BT_MAX_BYTES  24

/*
 * bt                    status of UART5 / BM77
 * bt reset [eeprom]     reset the module (PA0 -> RST_N), normal mode or write EEPROM mode (PC0 -> P20 low)
 * bt baud <rate>        UART5 baud (nominal BM77 rate, e.g. 115200)
 * bt send <text>        send text + CR LF (auto pattern: appears on the phone)
 * bt hex <bytes>        send raw bytes, e.g. bt hex AA 00 01 01 FE
 * bt cmd <op> [params]  send a manual-pattern packet, length and checksum added, e.g. bt cmd 01
 * bt info               = bt cmd 01 (Read Local Information: version, BT address)
 * bt mon on|off         print what the module sends
 * bt bridge             console <-> BM77 pass-through, Ctrl+X ends
 */
static void cmd_bt(int argc, char *argv[])
{
  uint8_t bytes[BT_MAX_BYTES];
  int32_t value;
  int count;

  if (argc == 1)
  {
    bm77_status_t st;

    bm77_get_status(&st);
    serial_printf("BM77 UART5: %lu baud (UART set to %lu), %s mode, monitor %s\r\n",
                  (unsigned long)st.nominal_baud, (unsigned long)st.actual_baud,
                  (st.mode == BM77_MODE_EEPROM) ? "WRITE EEPROM" : "normal", st.monitor ? "on" : "off");
    serial_printf("  rx %lu bytes, tx %lu bytes, rx errors %lu, dropped %lu\r\n",
                  (unsigned long)st.rx_bytes, (unsigned long)st.tx_bytes,
                  (unsigned long)st.rx_errors, (unsigned long)st.rx_dropped);
    serial_printf("  AA packets: %lu good, %lu bad checksum\r\n",
                  (unsigned long)st.packets, (unsigned long)st.bad_checksums);
    return;
  }

  if ((argc == 2) && (strcmp(argv[1], "reset") == 0))
  {
    bm77_reset(BM77_MODE_NORMAL);
    serial_write("BM77 reset, normal mode\r\n");
  }
  else if ((argc == 3) && (strcmp(argv[1], "reset") == 0) && (strcmp(argv[2], "eeprom") == 0))
  {
    bm77_reset(BM77_MODE_EEPROM);
    serial_write("BM77 reset, WRITE EEPROM mode (bt reset = back to normal)\r\n");
  }
  else if ((argc == 3) && (strcmp(argv[1], "baud") == 0))
  {
    if (!parse_int(argv[2], &value) || (value <= 0) || !bm77_set_baud((uint32_t)value))
    {
      serial_write("Error: 9600, 19200, 38400, 57600, 115200, 230400 or 460800\r\n");
      return;
    }
    serial_printf("UART5 baud %ld\r\n", (long)value);
  }
  else if ((argc >= 3) && (strcmp(argv[1], "send") == 0))
  {
    const char *text = text_after_words(2);

    bm77_send((const uint8_t *)text, strlen(text));
    bm77_send((const uint8_t *)"\r\n", 2U);
    serial_printf("Sent %u bytes\r\n", (unsigned int)(strlen(text) + 2U));
  }
  else if ((argc >= 3) && (strcmp(argv[1], "hex") == 0))
  {
    count = parse_hex_bytes(text_after_words(2), bytes, BT_MAX_BYTES);
    if (count <= 0)
    {
      serial_printf("Error: hex bytes, e.g. bt hex AA 00 01 01 FE (max %d)\r\n", BT_MAX_BYTES);
      return;
    }
    bm77_send(bytes, (size_t)count);
    serial_printf("Sent %d bytes\r\n", count);
  }
  else if ((argc >= 3) && (strcmp(argv[1], "cmd") == 0))
  {
    count = parse_hex_bytes(text_after_words(2), bytes, BT_MAX_BYTES);
    if (count <= 0)
    {
      serial_write("Error: bt cmd <opcode> [params], hex, e.g. bt cmd 01\r\n");
      return;
    }
    bm77_send_command(bytes[0], &bytes[1], (size_t)(count - 1));
  }
  else if ((argc == 2) && (strcmp(argv[1], "info") == 0))
  {
    bm77_send_command(0x01U, NULL, 0U);
  }
  else if ((argc == 3) && (strcmp(argv[1], "mon") == 0) &&
           ((strcmp(argv[2], "on") == 0) || (strcmp(argv[2], "off") == 0)))
  {
    bm77_set_monitor(strcmp(argv[2], "on") == 0);
    serial_printf("BM77 monitor %s\r\n", argv[2]);
  }
  else if ((argc == 2) && (strcmp(argv[1], "bridge") == 0))
  {
    serial_write("Bridge to BM77, Ctrl+X ends\r\n");
    bm77_set_bridge(true);
  }
  else
  {
    serial_write("Usage: bt [reset [eeprom]|baud <r>|send <text>|hex <bytes>|cmd <op> [params]|info|mon on|off|bridge]\r\n");
  }
}
