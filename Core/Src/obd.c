/**
  * @file    obd.c
  * @brief   Vehicle speed from OBD-II (service 01, PID 0x0D) over CAN.
  *
  * Request:  ID 0x7DF (broadcast to all ECUs)   02 01 0D 00 00 00 00 00
  * Response: ID 0x7E8..0x7EF (ECU 1..8)          03 41 0D <speed km/h> ...
  * Byte 0 is the ISO 15765-2 single-frame header: upper nibble 0, lower nibble = payload length.
  *
  * Any other PID of service 01 can be asked once with obd_query_pids() ("obd <pid>" and
 * "obd fuel" commands). The PIDs are asked one after another, before the next speed request;
 * every answer that arrives within obd_timeout_ms is printed (several ECUs may answer the
 * broadcast request).
 *
 * Timing: TIM6 ticks every speed_poll_ms and marks a request as due. The request is
  * sent from obd_poll() as soon as no other request is waiting for its response.
  * A request without a response within obd_timeout_ms is cancelled.
  */
#include "obd.h"
#include "can_bus.h"
#include "config.h"
#include "periodic_timer.h"
#include "serial.h"
#include "stm32f1xx_hal.h"
#include "vehicle_data.h"
#include <stdarg.h>
#include <stdio.h>

#define OBD_REQUEST_ID              0x7DFU
#define OBD_RESPONSE_ID_FIRST       0x7E8U
#define OBD_RESPONSE_ID_LAST        0x7EFU
#define OBD_RESPONSE_ID_MASK        0x7F8U    /* matches 0x7E8..0x7EF */

#define OBD_SERVICE_CURRENT_DATA    0x01U
#define OBD_POSITIVE_RESPONSE       0x40U     /* added to the service number in a response */
#define OBD_PID_VEHICLE_SPEED       0x0DU
#define OBD_NEGATIVE_RESPONSE       0x7FU     /* 7F <service> <reason code> */
#define OBD_TEMPERATURE_OFFSET      40
#define OBD_MAX_QUERY_PIDS          16U

#define ISOTP_SINGLE_FRAME          0x0U

typedef enum
{
  OBD_IDLE,
  OBD_WAITING_FOR_RESPONSE
} obd_state_t;

static struct
{
  obd_state_t state;
  bool        request_due;
  uint32_t    request_time_ms;
  bool        speed_valid;
  uint8_t     speed_kmh;
  uint32_t    speed_time_ms;
  obd_stats_t stats;
  bool        simulated;
  uint8_t     simulated_kmh;
  bool        suspended;
  uint8_t     waiting_pid;          /* PID of the request in progress */
  uint8_t     query_list[OBD_MAX_QUERY_PIDS];   /* PIDs asked by obd_query_pids() */
  uint32_t    query_count;
  uint32_t    query_next;           /* index of the next PID to ask */
  bool        query_active;         /* the request in progress is a query */
  bool        query_raw;            /* print the bytes too, not only the value */
  uint32_t    repeat_period_ms;     /* obd_repeat_start(): ask the list again; 0 = off */
  uint32_t    repeat_next_ms;
  uint8_t     query_pid;
  bool        query_answered;
  uint32_t    query_listen_until_ms;
  obd_answer_handler_t handler;     /* NULL: answers are printed on the console */
} obd;

static bool obd_send_request(uint8_t pid);
static void obd_handle_responses(uint32_t now_ms);
static bool obd_parse_response(const can_frame_t *frame, uint8_t *pid, const uint8_t **data, uint8_t *length);
static bool obd_parse_negative(const can_frame_t *frame, uint8_t *reason);
static void obd_print_query_answer(uint32_t ecu_id, uint8_t pid, const uint8_t *data, uint8_t length, bool raw);
static void print_value(const char *indent, const char *label, const char *format, ...)
  __attribute__((format(printf, 3, 4)));

void obd_init(void)
{
  can_bus_init(OBD_RESPONSE_ID_FIRST, OBD_RESPONSE_ID_MASK, vehicle_data_ids, vehicle_data_id_count);

  obd.state = OBD_IDLE;
  obd.request_due = true;   /* first request right away */

  periodic_timer_init((uint32_t)config_get()->speed_poll_ms);
}

void obd_poll(uint32_t now_ms)
{
  const config_t *cfg = config_get();

  if (obd.suspended)
  {
    return;
  }

  periodic_timer_set_period((uint32_t)cfg->speed_poll_ms);   /* follows "set speed_poll_ms" */

  obd_handle_responses(now_ms);

  if ((obd.state == OBD_WAITING_FOR_RESPONSE) &&
      ((now_ms - obd.request_time_ms) >= (uint32_t)cfg->obd_timeout_ms))
  {
    can_bus_abort_pending();
    obd.state = OBD_IDLE;
    if (obd.query_active)
    {
      obd.query_active = false;
      if (!obd.query_answered)
      {
        if (obd.handler != NULL)
        {
          obd.handler(obd.waiting_pid, OBD_ANSWER_NONE, NULL, 0U);
        }
        else
        {
          serial_printf("OBD PID %02X: no response\r\n", (unsigned int)obd.waiting_pid);
        }
      }
    }
    else
    {
      obd.stats.timeouts++;
    }
    if (cfg->log_level >= LOG_INFO)
    {
      //serial_write("OBD response timeout\r\n");
    }
  }

  if (periodic_timer_elapsed())
  {
    obd.request_due = true;
  }

  if ((obd.repeat_period_ms != 0U) && (obd.query_next >= obd.query_count) && !obd.query_active &&
      ((int32_t)(now_ms - obd.repeat_next_ms) >= 0))
  {
    if (obd.handler == NULL)
    {
      serial_printf("--- %lu.%03lu s ---\r\n", (unsigned long)(now_ms / 1000U), (unsigned long)(now_ms % 1000U));
    }
    obd.query_next = 0U;
    obd.repeat_next_ms += obd.repeat_period_ms;
    if ((int32_t)(now_ms - obd.repeat_next_ms) >= 0)
    {
      obd.repeat_next_ms = now_ms + obd.repeat_period_ms;   /* answers took longer than the period */
    }
  }

  /* The speed request goes first: the oiler depends on it, a list of slow or
     unsupported PIDs must not make the speed reading old. */
  if (obd.request_due && (obd.state == OBD_IDLE))
  {
    obd.request_due = false;
    if (obd_send_request(OBD_PID_VEHICLE_SPEED))
    {
      obd.stats.requests++;
      obd.waiting_pid = OBD_PID_VEHICLE_SPEED;
      obd.request_time_ms = now_ms;
      obd.state = OBD_WAITING_FOR_RESPONSE;
    }
    else
    {
      obd.stats.send_errors++;
      if (cfg->log_level >= LOG_INFO)
      {
        serial_write("CAN transmit error\r\n");
      }
    }
  }

  if ((obd.query_next < obd.query_count) && (obd.state == OBD_IDLE))
  {
    obd.query_pid = obd.query_list[obd.query_next++];
    if (obd_send_request(obd.query_pid))
    {
      obd.query_active = true;
      obd.waiting_pid = obd.query_pid;
      obd.query_answered = false;
      obd.query_listen_until_ms = now_ms + (uint32_t)cfg->obd_timeout_ms;
      obd.request_time_ms = now_ms;
      obd.state = OBD_WAITING_FOR_RESPONSE;
    }
    else
    {
      serial_write("OBD: CAN transmit error\r\n");
    }
  }
}

bool obd_get_speed(uint8_t *speed_kmh, uint32_t *age_ms)
{
  if (obd.simulated)
  {
    if (speed_kmh != NULL)
    {
      *speed_kmh = obd.simulated_kmh;
    }
    if (age_ms != NULL)
    {
      *age_ms = 0U;
    }
    return true;
  }

  if (speed_kmh != NULL)
  {
    *speed_kmh = obd.speed_kmh;
  }
  if (age_ms != NULL)
  {
    *age_ms = HAL_GetTick() - obd.speed_time_ms;
  }
  return obd.speed_valid;
}

void obd_get_stats(obd_stats_t *stats)
{
  *stats = obd.stats;
}

bool obd_query_pids(const uint8_t *pids, uint32_t count, bool raw)
{
  if (obd.suspended)
  {
    return false;
  }

  obd.repeat_period_ms = 0U;
  obd.query_count = 0U;   /* a running list is replaced */
  obd.handler = NULL;
  obd.query_raw = raw;
  obd.query_next = 0U;
  for (uint32_t i = 0U; (i < count) && (i < OBD_MAX_QUERY_PIDS); i++)
  {
    obd.query_list[i] = pids[i];
  }
  obd.query_count = (count < OBD_MAX_QUERY_PIDS) ? count : OBD_MAX_QUERY_PIDS;
  return true;
}

bool obd_repeat_start(const uint8_t *pids, uint32_t count, uint32_t period_ms)
{
  if (!obd_query_pids(pids, count, false))
  {
    return false;
  }
  obd.query_next = obd.query_count;   /* the first round starts from obd_poll() */
  obd.repeat_next_ms = HAL_GetTick();
  obd.repeat_period_ms = period_ms;
  return true;
}

void obd_repeat_stop(void)
{
  obd.repeat_period_ms = 0U;
  obd.handler = NULL;
  obd.query_count = 0U;   /* remaining PIDs are not asked, late answers not printed */
  obd.query_next = 0U;
}

bool obd_is_repeating(void)
{
  return (obd.repeat_period_ms != 0U) && (obd.handler == NULL);
}

bool obd_query_start(const uint8_t *pids, uint32_t count, uint32_t period_ms, obd_answer_handler_t handler)
{
  if (!obd_query_pids(pids, count, false))
  {
    return false;
  }
  obd.handler = handler;
  if (period_ms != 0U)
  {
    obd.query_next = obd.query_count;   /* the first round starts from obd_poll() */
    obd.repeat_next_ms = HAL_GetTick();
    obd.repeat_period_ms = period_ms;
  }
  return true;
}

bool obd_query_handler_active(obd_answer_handler_t handler)
{
  return (handler != NULL) && (obd.handler == handler) &&
         ((obd.repeat_period_ms != 0U) || (obd.query_next < obd.query_count) || obd.query_active);
}

void obd_suspend(void)
{
  obd_repeat_stop();
  obd.suspended = true;
  obd.state = OBD_IDLE;
}

void obd_resume(void)
{
  obd.suspended = false;
  obd.state = OBD_IDLE;
  obd.query_active = false;
  obd.request_due = true;
}

void obd_simulate_speed(uint8_t speed_kmh)
{
  obd.simulated_kmh = speed_kmh;
  obd.simulated = true;
}

void obd_simulate_speed_off(void)
{
  obd.simulated = false;
}

bool obd_speed_is_simulated(void)
{
  return obd.simulated;
}

static bool obd_send_request(uint8_t pid)
{
  const can_frame_t request =
  {
    .id = OBD_REQUEST_ID,
    .length = 8U,
    .data = { 2U, OBD_SERVICE_CURRENT_DATA, pid, 0U, 0U, 0U, 0U, 0U }
  };

  return can_bus_send(&request);
}

static void obd_handle_responses(uint32_t now_ms)
{
  can_frame_t frame;
  uint8_t pid;
  const uint8_t *data;
  uint8_t length;
  uint8_t reason;
  const bool query_listening = (obd.query_count != 0U) &&
                               ((int32_t)(now_ms - obd.query_listen_until_ms) < 0);

  while (can_bus_receive(&frame))
  {
    if (obd_parse_response(&frame, &pid, &data, &length))
    {
      if ((pid == OBD_PID_VEHICLE_SPEED) && (length >= 1U))
      {
        obd.speed_kmh = data[0];
        obd.speed_time_ms = now_ms;
        obd.speed_valid = true;
        obd.stats.responses++;

        if (config_get()->log_level >= LOG_INFO)
        {
          serial_printf("Speed: %u km/h\r\n", (unsigned int)data[0]);
        }
      }
      if (query_listening && (pid == obd.query_pid))
      {
        if (obd.handler != NULL)
        {
          obd.handler(pid, OBD_ANSWER_DATA, data, length);
        }
        else
        {
          obd_print_query_answer(frame.id, pid, data, length, obd.query_raw);
        }
        obd.query_answered = true;
      }
      if ((obd.state == OBD_WAITING_FOR_RESPONSE) && (pid == obd.waiting_pid))
      {
        obd.state = OBD_IDLE;
        obd.query_active = false;
      }
    }
    else if (obd_parse_negative(&frame, &reason))
    {
      if (query_listening)
      {
        if (obd.handler != NULL)
        {
          obd.handler(obd.query_pid, OBD_ANSWER_REFUSED, &reason, 1U);
        }
        else
        {
          serial_printf("OBD ECU %03lX: refused (reason %02X%s)\r\n", (unsigned long)frame.id,
                        (unsigned int)reason, (reason == 0x12U) ? ", PID not supported" : "");
        }
        obd.query_answered = true;
      }
      if ((obd.state == OBD_WAITING_FOR_RESPONSE) && obd.query_active)
      {
        obd.state = OBD_IDLE;
        obd.query_active = false;
      }
    }
    else
    {
      vehicle_data_handle_frame(&frame);   /* broadcast frames (voltage, odometer) */
    }
  }
}

/* Single frame "<len> 41 <pid> <data...>" from one of the ECU response IDs. */
static bool obd_parse_response(const can_frame_t *frame, uint8_t *pid, const uint8_t **data, uint8_t *length)
{
  const uint8_t frame_type = frame->data[0] >> 4;
  const uint8_t payload_length = frame->data[0] & 0x0FU;

  if (frame->extended || frame->remote)
  {
    return false;
  }
  if ((frame->id < OBD_RESPONSE_ID_FIRST) || (frame->id > OBD_RESPONSE_ID_LAST))
  {
    return false;
  }
  if (frame_type != ISOTP_SINGLE_FRAME)
  {
    return false;
  }
  if ((payload_length < 3U) || (payload_length > (frame->length - 1U)))
  {
    return false;   /* service + PID + at least one data byte */
  }
  if (frame->data[1] != (OBD_SERVICE_CURRENT_DATA + OBD_POSITIVE_RESPONSE))
  {
    return false;
  }

  *pid = frame->data[2];
  *data = &frame->data[3];
  *length = (uint8_t)(payload_length - 2U);
  return true;
}

/* "03 7F 01 <reason>" */
static bool obd_parse_negative(const can_frame_t *frame, uint8_t *reason)
{
  if (frame->extended || frame->remote ||
      (frame->id < OBD_RESPONSE_ID_FIRST) || (frame->id > OBD_RESPONSE_ID_LAST) ||
      (frame->length < 4U) || (frame->data[0] != 0x03U) ||
      (frame->data[1] != OBD_NEGATIVE_RESPONSE) || (frame->data[2] != OBD_SERVICE_CURRENT_DATA))
  {
    return false;
  }

  *reason = frame->data[3];
  return true;
}

/* "<indent><label padded to 28>\t<value>": the values start in one column */
static void print_value(const char *indent, const char *label, const char *format, ...)
{
  char value[48];
  va_list args;

  va_start(args, format);
  (void)vsnprintf(value, sizeof(value), format, args);
  va_end(args);

  serial_printf("%s%-28s\t%s", indent, label, value);
}

static void obd_print_query_answer(uint32_t ecu_id, uint8_t pid, const uint8_t *data, uint8_t length, bool raw)
{
  char line[112];
  const char *indent = raw ? "  " : "";
  int n = snprintf(line, sizeof(line), "OBD ECU %03lX PID %02X:", (unsigned long)ecu_id, (unsigned int)pid);

  for (uint8_t i = 0U; (i < length) && (n < (int)sizeof(line) - 4); i++)
  {
    n += snprintf(&line[n], sizeof(line) - (size_t)n, " %02X", (unsigned int)data[i]);
  }
  if (raw)
  {
    serial_printf("%s\r\n", line);
  }

  /* PIDs 00, 20, 40...: bit 7 of byte A = PID+1 supported ... bit 0 of byte D = PID+32 */
  if (((pid % 0x20U) == 0U) && (length >= 4U))
  {
    n = snprintf(line, sizeof(line), "  supported:");
    for (uint32_t bit = 0U; bit < 32U; bit++)
    {
      if ((data[bit / 8U] & (0x80U >> (bit % 8U))) != 0U)
      {
        if (n > (int)sizeof(line) - 5)
        {
          serial_printf("%s\r\n", line);
          n = snprintf(line, sizeof(line), "            ");
        }
        n += snprintf(&line[n], sizeof(line) - (size_t)n, " %02X", (unsigned int)(pid + bit + 1U));
      }
    }
    serial_printf("%s\r\n", line);
    return;
  }

  switch (pid)
  {
    case 0x05U:
      print_value(indent, "coolant temperature", "%d C\r\n", (int)data[0] - OBD_TEMPERATURE_OFFSET);
      break;
    case 0x0FU:
      print_value(indent, "intake air temperature", "%d C\r\n", (int)data[0] - OBD_TEMPERATURE_OFFSET);
      break;
    case 0x46U:
      print_value(indent, "ambient air temperature", "%d C\r\n", (int)data[0] - OBD_TEMPERATURE_OFFSET);
      break;
    case 0x5CU:
      print_value(indent, "engine oil temperature", "%d C\r\n", (int)data[0] - OBD_TEMPERATURE_OFFSET);
      break;
    case 0x0DU:
      print_value(indent, "vehicle speed", "%u km/h\r\n", (unsigned int)data[0]);
      break;
    case 0x0CU:
      if (length >= 2U)
      {
        print_value(indent, "engine speed", "%u rpm\r\n", (unsigned int)((((uint32_t)data[0] << 8) | data[1]) / 4U));
      }
      break;
    case 0x04U:
      print_value(indent, "calculated engine load", "%lu %%\r\n", (unsigned long)((data[0] * 100U + 127U) / 255U));
      break;
    case 0x06U:
    case 0x07U:
      print_value(indent, (pid == 0x06U) ? "short term fuel trim" : "long term fuel trim",
                  "%d %%\r\n", (((int)data[0] - 128) * 100) / 128);
      break;
    case 0x0BU:
      print_value(indent, "intake manifold pressure", "%u kPa\r\n", (unsigned int)data[0]);
      break;
    case 0x0EU:
    {
      const int half_degrees = (int)data[0] - 128;   /* A / 2 - 64 degrees */
      const int magnitude = (half_degrees < 0) ? -half_degrees : half_degrees;
      print_value(indent, "ignition timing advance", "%s%d.%d deg\r\n", (half_degrees < 0) ? "-" : "",
                    magnitude / 2, (magnitude % 2) * 5);
    }
      break;
    case 0x11U:
    case 0x45U:
    case 0x47U:
    case 0x4CU:
      print_value(indent, "throttle", "%lu %%\r\n", (unsigned long)((data[0] * 100U + 127U) / 255U));
      break;
    case 0x1FU:
      if (length >= 2U)
      {
        print_value(indent, "run time since start", "%lu s\r\n", (unsigned long)(((uint32_t)data[0] << 8) | data[1]));
      }
      break;
    case 0x21U:
    case 0x31U:
      if (length >= 2U)
      {
        print_value(indent, (pid == 0x21U) ? "distance with MIL on" : "distance since codes cleared", "%lu km\r\n",
                      (unsigned long)(((uint32_t)data[0] << 8) | data[1]));
      }
      break;
    case 0x43U:
      if (length >= 2U)
      {
        print_value(indent, "absolute engine load", "%lu %%\r\n",
                      (unsigned long)(((((uint32_t)data[0] << 8) | data[1]) * 100U + 127U) / 255U));
      }
      break;
    case 0x44U:
      if (length >= 2U)
      {
        const uint32_t lambda_x1000 = ((((uint32_t)data[0] << 8) | data[1]) * 2000U) / 65536U;
        print_value(indent, "commanded lambda", "%lu.%03lu\r\n", (unsigned long)(lambda_x1000 / 1000U),
                      (unsigned long)(lambda_x1000 % 1000U));
      }
      break;
    case 0x42U:
      if (length >= 2U)
      {
        const uint32_t mv = ((uint32_t)data[0] << 8) | data[1];
        print_value(indent, "control module voltage", "%lu.%03lu V\r\n", (unsigned long)(mv / 1000U),
                      (unsigned long)(mv % 1000U));
      }
      break;
    default:
      if (!raw)
      {
        serial_printf("%s\r\n", line);   /* no decoder: show the bytes */
      }
      break;
  }
}
