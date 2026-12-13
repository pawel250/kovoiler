/**
  * @file    console.c
  * @brief   Text commands on the serial console. See console.h for the list.
  *
  * Characters are echoed. Enter (CR or LF) runs the line, Backspace deletes.
  */
#include "console.h"
#include "can_bus.h"
#include "config.h"
#include "obd.h"
#include "oiler.h"
#include "serial.h"
#include "temperature.h"
#include "valve.h"
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX_LENGTH   64U
#define MAX_ARGS          4U
#define PROMPT            "> "

#define CHAR_BACKSPACE    '\b'
#define CHAR_DELETE       0x7F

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
static void cmd_prime(int argc, char *argv[]);
static void cmd_sim(int argc, char *argv[]);

static const command_t commands[] =
{
  { "help",     "help                  this list",                       cmd_help     },
  { "get",      "get [name]            show one or all parameters",      cmd_get      },
  { "set",      "set <name> <value>    change a parameter",              cmd_set      },
  { "save",     "save                  store parameters in flash",       cmd_save     },
  { "defaults", "defaults              restore default parameters",      cmd_defaults },
  { "status",   "status                current readings",                cmd_status   },
  { "prime",    "prime <ms>            open the valve (test, filling the oil line)", cmd_prime    },
  { "sim",      "sim <speed|temp> <v|off>  force a reading (bench test)",  cmd_sim      },
};

#define COMMAND_COUNT  (sizeof(commands) / sizeof(commands[0]))

static char     line[LINE_MAX_LENGTH];
static uint32_t line_length;
static char     previous_char;

static void handle_char(char c);
static void execute_line(char *text);
static int  split_arguments(char *text, char *argv[], int max_args);
static bool parse_int(const char *text, int32_t *value);
static void print_param(const config_param_t *param);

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
    handle_char(c);
  }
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
    serial_write(PROMPT);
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
  const int argc = split_arguments(text, argv, (int)MAX_ARGS);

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

  oiler_get_status(&oiler_status);
  valve_get_stats(&valve_stats);
  serial_printf("Oiler: %lu / %ld m to next dose%s, doses %lu, last %lu ms\r\n",
                (unsigned long)oiler_status.distance_m, (long)config_get()->dose_distance_m,
                oiler_status.speed_ok ? "" : " (no speed, paused)",
                (unsigned long)oiler_status.doses, (unsigned long)oiler_status.last_pulse_ms);
  serial_printf("Valve: %s, pulses %lu, total open %lu ms\r\n",
                valve_is_open() ? "OPEN" : "closed",
                (unsigned long)valve_stats.pulses, (unsigned long)valve_stats.total_open_ms);

  obd_get_stats(&obd_stats);
  serial_printf("OBD:   requests %lu, responses %lu, timeouts %lu, send errors %lu\r\n",
                (unsigned long)obd_stats.requests, (unsigned long)obd_stats.responses,
                (unsigned long)obd_stats.timeouts, (unsigned long)obd_stats.send_errors);

  can_bus_get_status(&can);
  serial_printf("CAN:   %s, TEC %u, REC %u, lost frames %lu\r\n",
                can.bus_off ? "BUS-OFF" : (can.error_passive ? "error passive" : "error active"),
                (unsigned int)can.tx_error_count, (unsigned int)can.rx_error_count,
                (unsigned long)can.rx_frames_lost);
}

static void cmd_prime(int argc, char *argv[])
{
  int32_t duration_ms;
  const int32_t max_ms = config_get()->pulse_max_ms;

  if ((argc != 2) || !parse_int(argv[1], &duration_ms))
  {
    serial_write("Usage: prime <ms>\r\n");
    return;
  }
  if ((duration_ms < 1) || (duration_ms > max_ms))
  {
    serial_printf("Error: allowed 1 .. %ld ms (pulse_max_ms)\r\n", (long)max_ms);
    return;
  }
  if (!valve_pulse((uint32_t)duration_ms))
  {
    serial_write("Error: valve is already open\r\n");
    return;
  }

  serial_printf("Valve open for %ld ms\r\n", (long)duration_ms);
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
