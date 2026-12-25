/**
  * @file    app_link.c
  * @brief   Line protocol for the phone app over the BM77. See app_link.h for the commands.
  *
  * STATUS answer, one line, keys in this order (values that are not known are "-"):
  *   t          uptime ms
  *   spd        speed km/h          spd_age  ms since the reading   spd_sim  1 = simulated
  *   tmp        temperature 0.1 C   tmp_sim  1 = simulated
  *   bat        battery 0.1 V (CAN 0x103)
  *   odo        odometer km (CAN 0x351)
  *   dist       m since the last dose   dose  m between doses (oiler_dose_distance_m())
  *   run        1 = recent speed, oiler counting; 0 = paused
  *   doses      doses since power-up    pulse ms of one pump stroke (pulse_ms)
  *   valve      1 = pump energised      pulses  strokes since power-up
  *   left       strokes left in a PUMP series
  *   oil        oil pumped since power-up, ul (pulses * pump_ml_1000p)
  *   obd_req, obd_resp, obd_to          speed request counters
  *   can        ok | passive | off (bus-off) | listen (CAN monitor on)
  *   saved      1 = parameters in flash equal the active ones
  */
#include "app_link.h"
#include "bm77.h"
#include "can_bus.h"
#include "can_monitor.h"
#include "config.h"
#include "obd.h"
#include "oiler.h"
#include "stm32f1xx_hal.h"
#include "temperature.h"
#include "valve.h"
#include "vehicle_data.h"
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LINE_MAX_LENGTH   96U
#define MAX_ARGS          4U
#define OUT_MAX           256U
#define OBD_MAX_PIDS      16U
#define OBD_PERIOD_MIN_MS 500
#define OBD_PERIOD_MAX_MS 60000
#define SIM_SPEED_MAX_KMH 255
#define SIM_TEMP_MIN_C    (-40)
#define SIM_TEMP_MAX_C    125

typedef struct
{
  const char *name;
  void (*handler)(int argc, char *argv[]);
} app_command_t;

static char     line[LINE_MAX_LENGTH];
static uint32_t line_length;
static bool     line_overflow;
static uint32_t last_rx_ms;
static uint8_t  previous_byte;

static void execute_line(char *text);
static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));
static bool parse_int(const char *text, int32_t *value);
static void obd_answer(uint8_t pid, obd_answer_t kind, const uint8_t *data, uint8_t length);

static void cmd_hello(int argc, char *argv[]);
static void cmd_params(int argc, char *argv[]);
static void cmd_set(int argc, char *argv[]);
static void cmd_save(int argc, char *argv[]);
static void cmd_defaults(int argc, char *argv[]);
static void cmd_status(int argc, char *argv[]);
static void cmd_obd(int argc, char *argv[]);
static void cmd_pump(int argc, char *argv[]);
static void cmd_sim(int argc, char *argv[]);

static const app_command_t commands[] =
{
  { "HELLO",    cmd_hello    },
  { "PARAMS",   cmd_params   },
  { "SET",      cmd_set      },
  { "SAVE",     cmd_save     },
  { "DEFAULTS", cmd_defaults },
  { "STATUS",   cmd_status   },
  { "OBD",      cmd_obd      },
  { "PUMP",     cmd_pump     },
  { "SIM",      cmd_sim      },
};

#define COMMAND_COUNT  (sizeof(commands) / sizeof(commands[0]))

void app_link_rx_byte(uint8_t byte)
{
  const bool lf_after_cr = (byte == '\n') && (previous_byte == '\r');

  previous_byte = byte;

  if ((byte == '\r') || (byte == '\n'))
  {
    /* CR, LF or CR LF end a line (the LF of CR LF is skipped) */
    if (!lf_after_cr && !line_overflow)
    {
      line[line_length] = '\0';
      last_rx_ms = HAL_GetTick();
      execute_line(line);
    }
    line_length = 0U;
    line_overflow = false;
  }
  else if ((byte >= ' ') && (byte <= '~'))
  {
    if (line_length < (LINE_MAX_LENGTH - 1U))
    {
      line[line_length++] = (char)byte;
    }
    else
    {
      line_overflow = true;   /* too long: the whole line is dropped */
    }
  }
  else
  {
    /* other bytes (e.g. BM77 manual-pattern packets) are ignored */
  }
}

void app_link_poll(uint32_t now_ms)
{
  /* Signed difference: last_rx_ms is taken with HAL_GetTick() inside bm77_poll(), so it can be
     a few ms newer than now_ms (read at the start of the main loop). Unsigned, that wraps to
     about 49 days and stopped the OBD list right after a command. */
  if (obd_query_handler_active(obd_answer) && ((int32_t)(now_ms - last_rx_ms) >= (int32_t)APP_LINK_TIMEOUT_MS))
  {
    obd_repeat_stop();   /* the phone is gone */
  }
}

static void out(const char *format, ...)
{
  char buffer[OUT_MAX];
  va_list args;
  int n;

  va_start(args, format);
  n = vsnprintf(buffer, sizeof(buffer) - 2U, format, args);
  va_end(args);

  if (n < 0)
  {
    return;
  }
  if ((size_t)n > (sizeof(buffer) - 3U))
  {
    n = (int)(sizeof(buffer) - 3U);
  }
  buffer[n++] = '\r';
  buffer[n++] = '\n';
  bm77_send((const uint8_t *)buffer, (size_t)n);
}

static void execute_line(char *text)
{
  char *argv[MAX_ARGS];
  int argc = 0;
  char *word = strtok(text, " \t");

  while ((word != NULL) && (argc < (int)MAX_ARGS))
  {
    argv[argc++] = word;
    word = strtok(NULL, " \t");
  }
  if (argc == 0)
  {
    return;
  }

  for (size_t i = 0U; i < COMMAND_COUNT; i++)
  {
    if (strcasecmp(argv[0], commands[i].name) == 0)
    {
      commands[i].handler(argc, argv);
      return;
    }
  }
  out("ERR %s unknown", argv[0]);
}

static bool parse_int(const char *text, int32_t *value)
{
  char *end;
  long number;

  errno = 0;
  number = strtol(text, &end, 10);
  if ((end == text) || (*end != '\0') || (errno == ERANGE) || (number < INT32_MIN) || (number > INT32_MAX))
  {
    return false;
  }
  *value = (int32_t)number;
  return true;
}

static void cmd_hello(int argc, char *argv[])
{
  (void)argc;
  (void)argv;
  out("HELLO kovoiler %d %s", APP_LINK_PROTOCOL, __DATE__);
}

static void cmd_params(int argc, char *argv[])
{
  (void)argc;
  (void)argv;

  for (size_t i = 0U; i < config_param_count(); i++)
  {
    const config_param_t *param = config_param_at(i);
    int32_t value = 0;

    (void)config_get_param(param->name, &value);
    out("PRM %s %ld %ld %ld %ld %s", param->name, (long)value, (long)param->min, (long)param->max,
        (long)param->default_value, (param->unit[0] != '\0') ? param->unit : "-");
  }
  out("END PARAMS %d", config_is_saved() ? 1 : 0);
}

static void cmd_set(int argc, char *argv[])
{
  int32_t value;
  config_status_t status;

  if ((argc != 3) || !parse_int(argv[2], &value))
  {
    out("ERR SET usage: SET <name> <value>");
    return;
  }
  status = config_set_param(argv[1], value);
  if (status != CONFIG_OK)
  {
    out("ERR SET %s %s", argv[1], config_status_text(status));
    return;
  }
  out("OK SET %s %ld", argv[1], (long)value);
}

static void cmd_save(int argc, char *argv[])
{
  config_status_t status;

  (void)argc;
  (void)argv;
  status = config_save();
  if (status == CONFIG_OK)
  {
    out("OK SAVE");
  }
  else
  {
    out("ERR SAVE %s", config_status_text(status));
  }
}

static void cmd_defaults(int argc, char *argv[])
{
  (void)argc;
  (void)argv;
  config_set_defaults();
  out("OK DEFAULTS");
}

/* Append " key=value" or " key=-" to the status line. */
static int add_field(char *buf, int n, size_t size, const char *key, bool valid, long value)
{
  if ((n < 0) || ((size_t)n >= size))
  {
    return n;
  }
  if (valid)
  {
    return n + snprintf(&buf[n], size - (size_t)n, " %s=%ld", key, value);
  }
  return n + snprintf(&buf[n], size - (size_t)n, " %s=-", key);
}

static void cmd_status(int argc, char *argv[])
{
  char buf[OUT_MAX - 4U];
  int n;
  uint8_t speed_kmh = 0U;
  uint32_t speed_age_ms = 0U;
  int32_t celsius_x10 = 0;
  uint32_t volts_x10 = 0U;
  uint32_t odometer_km = 0U;
  oiler_status_t oiler_status;
  valve_stats_t valve_stats;
  obd_stats_t obd_stats;
  can_bus_status_t can;
  can_monitor_status_t mon;
  const config_t *cfg = config_get();
  const bool speed_valid = obd_get_speed(&speed_kmh, &speed_age_ms);
  const bool temp_valid = temperature_get(&celsius_x10);
  const bool volts_valid = vehicle_data_get_voltage(&volts_x10);
  const bool odo_valid = vehicle_data_get_odometer(&odometer_km, NULL);
  const char *can_text;

  (void)argc;
  (void)argv;

  oiler_get_status(&oiler_status);
  valve_get_stats(&valve_stats);
  obd_get_stats(&obd_stats);
  can_bus_get_status(&can);
  can_monitor_get_status(&mon);

  if (mon.active)
  {
    can_text = "listen";
  }
  else if (can.bus_off)
  {
    can_text = "off";
  }
  else if (can.error_passive)
  {
    can_text = "passive";
  }
  else
  {
    can_text = "ok";
  }

  n = snprintf(buf, sizeof(buf), "STA t=%lu", (unsigned long)HAL_GetTick());
  n = add_field(buf, n, sizeof(buf), "spd", speed_valid, (long)speed_kmh);
  n = add_field(buf, n, sizeof(buf), "spd_age", speed_valid, (long)speed_age_ms);
  n = add_field(buf, n, sizeof(buf), "spd_sim", true, obd_speed_is_simulated() ? 1L : 0L);
  n = add_field(buf, n, sizeof(buf), "tmp", temp_valid, (long)celsius_x10);
  n = add_field(buf, n, sizeof(buf), "tmp_sim", true, temperature_is_simulated() ? 1L : 0L);
  n = add_field(buf, n, sizeof(buf), "bat", volts_valid, (long)volts_x10);
  n = add_field(buf, n, sizeof(buf), "odo", odo_valid, (long)odometer_km);
  n = add_field(buf, n, sizeof(buf), "dist", true, (long)oiler_status.distance_m);
  n = add_field(buf, n, sizeof(buf), "dose", true, (long)oiler_dose_distance_m(cfg));
  n = add_field(buf, n, sizeof(buf), "run", true, oiler_status.speed_ok ? 1L : 0L);
  n = add_field(buf, n, sizeof(buf), "doses", true, (long)oiler_status.doses);
  n = add_field(buf, n, sizeof(buf), "pulse", true, (long)cfg->pulse_ms);
  n = add_field(buf, n, sizeof(buf), "valve", true, valve_is_open() ? 1L : 0L);
  n = add_field(buf, n, sizeof(buf), "pulses", true, (long)valve_stats.pulses);
  n = add_field(buf, n, sizeof(buf), "left", true, (long)valve_stats.series_left);
  n = add_field(buf, n, sizeof(buf), "oil", true, (long)oiler_oil_used_ul(cfg));
  n = add_field(buf, n, sizeof(buf), "obd_req", true, (long)obd_stats.requests);
  n = add_field(buf, n, sizeof(buf), "obd_resp", true, (long)obd_stats.responses);
  n = add_field(buf, n, sizeof(buf), "obd_to", true, (long)obd_stats.timeouts);
  if ((n >= 0) && ((size_t)n < sizeof(buf)))
  {
    n += snprintf(&buf[n], sizeof(buf) - (size_t)n, " can=%s", can_text);
  }
  (void)add_field(buf, n, sizeof(buf), "saved", true, config_is_saved() ? 1L : 0L);

  out("%s", buf);
}

/* OBD <pid,pid,...> <ms>  |  OBD STOP */
static void cmd_obd(int argc, char *argv[])
{
  uint8_t pids[OBD_MAX_PIDS];
  uint32_t count = 0U;
  int32_t period_ms;
  char *p;

  if ((argc == 2) && (strcasecmp(argv[1], "STOP") == 0))
  {
    if (obd_query_handler_active(obd_answer))
    {
      obd_repeat_stop();
    }
    out("OK OBD STOP");
    return;
  }

  if ((argc != 3) || !parse_int(argv[2], &period_ms) ||
      ((period_ms != 0) && ((period_ms < OBD_PERIOD_MIN_MS) || (period_ms > OBD_PERIOD_MAX_MS))))
  {
    out("ERR OBD usage: OBD <pid,pid,...> <0|%d..%d ms> or OBD STOP", OBD_PERIOD_MIN_MS, OBD_PERIOD_MAX_MS);
    return;
  }

  p = argv[1];
  while (*p != '\0')
  {
    char *end;
    unsigned long pid;

    errno = 0;
    pid = strtoul(p, &end, 16);
    if ((end == p) || (pid > 0xFFUL) || (errno == ERANGE) || (*p == '-') || (count >= OBD_MAX_PIDS) ||
        ((*end != ',') && (*end != '\0')))
    {
      out("ERR OBD bad PID list (hex, comma separated, max %u)", (unsigned int)OBD_MAX_PIDS);
      return;
    }
    pids[count++] = (uint8_t)pid;
    p = (*end == ',') ? (end + 1) : end;
  }
  if (count == 0U)
  {
    out("ERR OBD empty PID list");
    return;
  }

  if (!obd_query_start(pids, count, (uint32_t)period_ms, obd_answer))
  {
    out("ERR OBD CAN monitor is on");
    return;
  }
  out("OK OBD %lu %ld", (unsigned long)count, (long)period_ms);
}

static void obd_answer(uint8_t pid, obd_answer_t kind, const uint8_t *data, uint8_t length)
{
  char buf[64];
  int n = snprintf(buf, sizeof(buf), "PID %02X", (unsigned int)pid);

  switch (kind)
  {
    case OBD_ANSWER_DATA:
      for (uint8_t i = 0U; (i < length) && (n < (int)sizeof(buf) - 4); i++)
      {
        n += snprintf(&buf[n], sizeof(buf) - (size_t)n, " %02X", (unsigned int)data[i]);
      }
      break;
    case OBD_ANSWER_REFUSED:
      (void)snprintf(&buf[n], sizeof(buf) - (size_t)n, " NEG %02X", (length > 0U) ? (unsigned int)data[0] : 0U);
      break;
    case OBD_ANSWER_NONE:
    default:
      (void)snprintf(&buf[n], sizeof(buf) - (size_t)n, " NR");
      break;
  }
  out("%s", buf);
}

static void cmd_pump(int argc, char *argv[])
{
  int32_t count;

  if ((argc == 2) && (strcasecmp(argv[1], "STOP") == 0))
  {
    valve_series_stop();
    out("OK PUMP STOP");
    return;
  }
  if ((argc != 2) || !parse_int(argv[1], &count))
  {
    out("ERR PUMP usage: PUMP <count> or PUMP STOP");
    return;
  }
  if ((count < 1) || (count > (int32_t)VALVE_MAX_SERIES))
  {
    out("ERR PUMP allowed 1..%u strokes", (unsigned int)VALVE_MAX_SERIES);
    return;
  }
  if (!valve_series_start((uint32_t)count))
  {
    out("ERR PUMP busy");
    return;
  }
  out("OK PUMP %ld", (long)count);
}

static void cmd_sim(int argc, char *argv[])
{
  int32_t value;

  if ((argc == 2) && (strcasecmp(argv[1], "OFF") == 0))
  {
    obd_simulate_speed_off();
    temperature_simulate_off();
  }
  else if ((argc == 3) && (strcasecmp(argv[1], "SPEED") == 0))
  {
    if (strcasecmp(argv[2], "OFF") == 0)
    {
      obd_simulate_speed_off();
    }
    else if (parse_int(argv[2], &value) && (value >= 0) && (value <= SIM_SPEED_MAX_KMH))
    {
      obd_simulate_speed((uint8_t)value);
    }
    else
    {
      out("ERR SIM speed 0..%d or OFF", SIM_SPEED_MAX_KMH);
      return;
    }
  }
  else if ((argc == 3) && (strcasecmp(argv[1], "TEMP") == 0))
  {
    if (strcasecmp(argv[2], "OFF") == 0)
    {
      temperature_simulate_off();
    }
    else if (parse_int(argv[2], &value) && (value >= SIM_TEMP_MIN_C) && (value <= SIM_TEMP_MAX_C))
    {
      temperature_simulate(value * 10);
    }
    else
    {
      out("ERR SIM temp %d..%d or OFF", SIM_TEMP_MIN_C, SIM_TEMP_MAX_C);
      return;
    }
  }
  else if (argc != 1)
  {
    out("ERR SIM usage: SIM | SIM SPEED <v|OFF> | SIM TEMP <v|OFF> | SIM OFF");
    return;
  }

  out("OK SIM %s %s", obd_speed_is_simulated() ? "on" : "off", temperature_is_simulated() ? "on" : "off");
}
