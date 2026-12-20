/**
  * @file    vehicle_data.c
  * @brief   Battery voltage and odometer from broadcast CAN frames. See vehicle_data.h.
  *
  * Frames come from obd.c (normal mode, through the list filter in can_bus.c) or from
  * can_monitor.c (listen-only mode), so the values are available in both modes.
  */
#include "vehicle_data.h"
#include "stm32f1xx_hal.h"

#define VOLTAGE_MAX_AGE_MS    1000U   /* frame every 20 ms */
#define ODOMETER_MAX_AGE_MS   3000U   /* frame every 100 ms */
#define ODOMETER_SHIFT        6U      /* raw / 64 = km */

const uint16_t vehicle_data_ids[] = { VEHICLE_ID_VOLTAGE, VEHICLE_ID_ODOMETER };
const uint32_t vehicle_data_id_count = sizeof(vehicle_data_ids) / sizeof(vehicle_data_ids[0]);

static struct
{
  bool     voltage_seen;
  uint32_t volts_x10;
  uint32_t voltage_ms;
  bool     odometer_seen;
  uint32_t odometer_raw;
  uint32_t odometer_ms;
} vehicle;

void vehicle_data_handle_frame(const can_frame_t *frame)
{
  if (frame->extended || frame->remote)
  {
    return;
  }

  if ((frame->id == VEHICLE_ID_VOLTAGE) && (frame->length >= 1U))
  {
    vehicle.volts_x10 = frame->data[0];
    vehicle.voltage_ms = frame->time_ms;
    vehicle.voltage_seen = true;
  }
  else if ((frame->id == VEHICLE_ID_ODOMETER) && (frame->length >= 3U))
  {
    vehicle.odometer_raw = ((uint32_t)frame->data[0] << 16) |
                           ((uint32_t)frame->data[1] << 8) |
                           (uint32_t)frame->data[2];
    vehicle.odometer_ms = frame->time_ms;
    vehicle.odometer_seen = true;
  }
  else
  {
    /* not ours */
  }
}

bool vehicle_data_get_voltage(uint32_t *volts_x10)
{
  *volts_x10 = vehicle.volts_x10;
  return vehicle.voltage_seen && ((HAL_GetTick() - vehicle.voltage_ms) <= VOLTAGE_MAX_AGE_MS);
}

bool vehicle_data_get_odometer(uint32_t *km, uint32_t *raw)
{
  *km = vehicle.odometer_raw >> ODOMETER_SHIFT;
  if (raw != NULL)
  {
    *raw = vehicle.odometer_raw;
  }
  return vehicle.odometer_seen && ((HAL_GetTick() - vehicle.odometer_ms) <= ODOMETER_MAX_AGE_MS);
}
