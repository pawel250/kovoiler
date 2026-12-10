/**
  * @file    obd.c
  * @brief   Vehicle speed from OBD-II (service 01, PID 0x0D) over CAN.
  *
  * Request:  ID 0x7DF (broadcast to all ECUs)   02 01 0D 00 00 00 00 00
  * Response: ID 0x7E8..0x7EF (ECU 1..8)          03 41 0D <speed km/h> ...
  * Byte 0 is the ISO 15765-2 single-frame header: upper nibble 0, lower nibble = payload length.
  */
#include "obd.h"
#include "can_bus.h"
#include "config.h"
#include "serial.h"
#include "stm32f1xx_hal.h"

#define OBD_REQUEST_ID              0x7DFU
#define OBD_RESPONSE_ID_FIRST       0x7E8U
#define OBD_RESPONSE_ID_LAST        0x7EFU
#define OBD_RESPONSE_ID_MASK        0x7F8U    /* matches 0x7E8..0x7EF */

#define OBD_SERVICE_CURRENT_DATA    0x01U
#define OBD_POSITIVE_RESPONSE       0x40U     /* added to the service number in a response */
#define OBD_PID_VEHICLE_SPEED       0x0DU

#define ISOTP_SINGLE_FRAME          0x0U

typedef enum
{
  OBD_IDLE,
  OBD_WAITING_FOR_RESPONSE
} obd_state_t;

static struct
{
  obd_state_t state;
  uint32_t    last_request_ms;
  bool        speed_valid;
  uint8_t     speed_kmh;
  uint32_t    speed_time_ms;
} obd;

static bool obd_send_speed_request(void);
static void obd_handle_responses(uint32_t now_ms);
static bool obd_parse_speed_response(const can_frame_t *frame, uint8_t *speed_kmh);

void obd_init(void)
{
  can_bus_init(OBD_RESPONSE_ID_FIRST, OBD_RESPONSE_ID_MASK);

  obd.state = OBD_IDLE;
  obd.last_request_ms = HAL_GetTick() - (uint32_t)config_get()->speed_poll_ms;   /* first request right away */
}

void obd_poll(uint32_t now_ms)
{
  const config_t *cfg = config_get();
  uint32_t since_request_ms;

  obd_handle_responses(now_ms);

  since_request_ms = now_ms - obd.last_request_ms;

  switch (obd.state)
  {
    case OBD_WAITING_FOR_RESPONSE:
      if (since_request_ms >= (uint32_t)cfg->obd_timeout_ms)
      {
        serial_write("OBD response timeout\r\n");
        obd.state = OBD_IDLE;
      }
      break;

    case OBD_IDLE:
    default:
      if (since_request_ms >= (uint32_t)cfg->speed_poll_ms)
      {
        obd.last_request_ms = now_ms;
        if (obd_send_speed_request())
        {
          obd.state = OBD_WAITING_FOR_RESPONSE;
        }
        else
        {
          serial_write("CAN transmit error\r\n");
        }
      }
      break;
  }
}

bool obd_get_speed(uint8_t *speed_kmh, uint32_t *age_ms)
{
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

static bool obd_send_speed_request(void)
{
  const can_frame_t request =
  {
    .id = OBD_REQUEST_ID,
    .length = 8U,
    .data = { 2U, OBD_SERVICE_CURRENT_DATA, OBD_PID_VEHICLE_SPEED, 0U, 0U, 0U, 0U, 0U }
  };

  return can_bus_send(&request);
}

static void obd_handle_responses(uint32_t now_ms)
{
  can_frame_t frame;
  uint8_t speed_kmh;

  while (can_bus_receive(&frame))
  {
    if (obd_parse_speed_response(&frame, &speed_kmh))
    {
      obd.speed_kmh = speed_kmh;
      obd.speed_time_ms = now_ms;
      obd.speed_valid = true;
      obd.state = OBD_IDLE;

      if (config_get()->log_level >= LOG_INFO)
      {
        serial_printf("Speed: %u km/h\r\n", (unsigned int)speed_kmh);
      }
    }
  }
}

static bool obd_parse_speed_response(const can_frame_t *frame, uint8_t *speed_kmh)
{
  const uint8_t frame_type = frame->data[0] >> 4;
  const uint8_t payload_length = frame->data[0] & 0x0FU;

  if ((frame->id < OBD_RESPONSE_ID_FIRST) || (frame->id > OBD_RESPONSE_ID_LAST))
  {
    return false;
  }
  if (frame->length < 4U)
  {
    return false;   /* header + service + PID + speed */
  }
  if (frame_type != ISOTP_SINGLE_FRAME)
  {
    return false;
  }
  if ((payload_length < 3U) || (payload_length > (frame->length - 1U)))
  {
    return false;
  }
  if (frame->data[1] != (OBD_SERVICE_CURRENT_DATA + OBD_POSITIVE_RESPONSE))
  {
    return false;
  }
  if (frame->data[2] != OBD_PID_VEHICLE_SPEED)
  {
    return false;
  }

  *speed_kmh = frame->data[3];
  return true;
}
