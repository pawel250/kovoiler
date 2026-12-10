/**
  * @file    can_bus.c
  * @brief   CAN2 driver (PB12 RX, PB13 TX), 500 kbit/s, standard 11-bit IDs only.
  *          Pins and clocks are configured in HAL_CAN_MspInit (stm32f1xx_hal_msp.c).
  *
  * Bit timing, PCLK1 = 36 MHz:
  *   prescaler 4 -> 9 MHz time quantum, 1 + 13 + 4 = 18 tq per bit
  *   -> 500 kbit/s, sample point 14/18 = 77.8 %
  */
#include "can_bus.h"
#include "main.h"

/* On STM32F105 filter banks 0..13 belong to CAN1, 14..27 to CAN2. */
#define CAN2_FIRST_FILTER_BANK  14U

/* In 32-bit filter scale the standard ID sits in bits 31..21 (i.e. bits 15..5 of the high half). */
#define FILTER_STD_ID(id)       ((uint32_t)(id) << 5U)
#define FILTER_MATCH_IDE_RTR    0x0006U   /* low half: require IDE = 0 (standard) and RTR = 0 (data) */

static CAN_HandleTypeDef hcan2;

static void can_bus_configure_filter(uint16_t accept_id, uint16_t accept_mask);

void can_bus_init(uint16_t accept_id, uint16_t accept_mask)
{
  hcan2.Instance = CAN2;
  hcan2.Init.Prescaler = 4;
  hcan2.Init.TimeSeg1 = CAN_BS1_13TQ;
  hcan2.Init.TimeSeg2 = CAN_BS2_4TQ;
  hcan2.Init.SyncJumpWidth = CAN_SJW_1TQ;
  hcan2.Init.Mode = CAN_MODE_NORMAL;
  hcan2.Init.TimeTriggeredMode = DISABLE;
  hcan2.Init.AutoBusOff = ENABLE;
  hcan2.Init.AutoWakeUp = DISABLE;
  hcan2.Init.AutoRetransmission = DISABLE;
  hcan2.Init.ReceiveFifoLocked = DISABLE;
  hcan2.Init.TransmitFifoPriority = DISABLE;

  if (HAL_CAN_Init(&hcan2) != HAL_OK)
  {
    Error_Handler();
  }

  can_bus_configure_filter(accept_id, accept_mask);

  if (HAL_CAN_Start(&hcan2) != HAL_OK)
  {
    Error_Handler();
  }
}

bool can_bus_send(const can_frame_t *frame)
{
  CAN_TxHeaderTypeDef header = {0};
  uint32_t mailbox;

  header.StdId = frame->id;
  header.IDE = CAN_ID_STD;
  header.RTR = CAN_RTR_DATA;
  header.DLC = frame->length;
  header.TransmitGlobalTime = DISABLE;

  return HAL_CAN_AddTxMessage(&hcan2, &header, frame->data, &mailbox) == HAL_OK;
}

bool can_bus_receive(can_frame_t *frame)
{
  CAN_RxHeaderTypeDef header;

  if (HAL_CAN_GetRxFifoFillLevel(&hcan2, CAN_RX_FIFO0) == 0U)
  {
    return false;
  }

  if (HAL_CAN_GetRxMessage(&hcan2, CAN_RX_FIFO0, &header, frame->data) != HAL_OK)
  {
    return false;
  }

  frame->id = (uint16_t)header.StdId;
  frame->length = (uint8_t)header.DLC;
  return true;
}

static void can_bus_configure_filter(uint16_t accept_id, uint16_t accept_mask)
{
  CAN_FilterTypeDef filter = {0};

  filter.FilterBank = CAN2_FIRST_FILTER_BANK;
  filter.SlaveStartFilterBank = CAN2_FIRST_FILTER_BANK;
  filter.FilterMode = CAN_FILTERMODE_IDMASK;
  filter.FilterScale = CAN_FILTERSCALE_32BIT;
  filter.FilterIdHigh = FILTER_STD_ID(accept_id);
  filter.FilterIdLow = 0U;
  filter.FilterMaskIdHigh = FILTER_STD_ID(accept_mask);
  filter.FilterMaskIdLow = FILTER_MATCH_IDE_RTR;
  filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
  filter.FilterActivation = ENABLE;

  if (HAL_CAN_ConfigFilter(&hcan2, &filter) != HAL_OK)
  {
    Error_Handler();
  }
}
