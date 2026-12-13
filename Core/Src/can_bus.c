/**
  * @file    can_bus.c
  * @brief   CAN2 driver (PB12 RX, PB13 TX), 500 kbit/s, standard 11-bit IDs only.
  *          Pins and clocks are configured in HAL_CAN_MspInit (stm32f1xx_hal_msp.c).
  *
  * Bit timing: 16 time quanta per bit, 1 (sync) + 13 (BS1) + 2 (BS2),
  * sample point 14/16 = 87.5 % (CiA recommendation for 500 kbit/s),
  * resynchronisation jump width 2 tq. The prescaler follows from PCLK1:
  *   prescaler = PCLK1 / (500 kbit/s * 16)   e.g. 24 MHz -> 3, 32 MHz -> 4
  *
  * Reception: the RX FIFO0 interrupt copies frames into a small queue,
  * can_bus_receive() takes them out in the main loop.
  *
  * Transmission: automatic retransmission is on, so a frame that loses
  * arbitration or hits a bus error is sent again by the hardware. If nobody
  * acknowledges it (ECU off) it would be repeated forever, so the caller
  * cancels it with can_bus_abort_pending() after its timeout.
  */
#include "can_bus.h"
#include "main.h"

/* On STM32F105 filter banks 0..13 belong to CAN1, 14..27 to CAN2. */
#define CAN2_FIRST_FILTER_BANK  14U

/* In 32-bit filter scale the standard ID sits in bits 31..21 (i.e. bits 15..5 of the high half). */
#define FILTER_STD_ID(id)       ((uint32_t)(id) << 5U)
#define FILTER_MATCH_IDE_RTR    0x0006U   /* low half: require IDE = 0 (standard) and RTR = 0 (data) */

#define CAN_BITRATE             500000U
#define CAN_TQ_PER_BIT          16U       /* 1 + 13 + 2 */

#define CAN_RX_IRQ_PRIORITY     5U
#define RX_QUEUE_SIZE           8U

static CAN_HandleTypeDef hcan2;

/* Queue: written only by the interrupt (head), read only by the main loop (tail). */
static can_frame_t       rx_queue[RX_QUEUE_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;
static volatile uint32_t rx_frames_lost;

static void can_bus_configure_filter(uint16_t accept_id, uint16_t accept_mask);
static uint32_t can_bus_prescaler(void);

void can_bus_init(uint16_t accept_id, uint16_t accept_mask)
{
  hcan2.Instance = CAN2;
  hcan2.Init.Prescaler = can_bus_prescaler();
  hcan2.Init.TimeSeg1 = CAN_BS1_13TQ;
  hcan2.Init.TimeSeg2 = CAN_BS2_2TQ;
  hcan2.Init.SyncJumpWidth = CAN_SJW_2TQ;
  hcan2.Init.Mode = CAN_MODE_NORMAL;
  hcan2.Init.TimeTriggeredMode = DISABLE;
  hcan2.Init.AutoBusOff = ENABLE;
  hcan2.Init.AutoWakeUp = DISABLE;
  hcan2.Init.AutoRetransmission = ENABLE;
  hcan2.Init.ReceiveFifoLocked = DISABLE;
  hcan2.Init.TransmitFifoPriority = DISABLE;

  if (HAL_CAN_Init(&hcan2) != HAL_OK)
  {
    Error_Handler();
  }

  can_bus_configure_filter(accept_id, accept_mask);

  HAL_NVIC_SetPriority(CAN2_RX0_IRQn, CAN_RX_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(CAN2_RX0_IRQn);

  if ((HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK) ||
      (HAL_CAN_Start(&hcan2) != HAL_OK))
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

void can_bus_abort_pending(void)
{
  (void)HAL_CAN_AbortTxRequest(&hcan2, CAN_TX_MAILBOX0 | CAN_TX_MAILBOX1 | CAN_TX_MAILBOX2);
}

bool can_bus_receive(can_frame_t *frame)
{
  if (rx_tail == rx_head)
  {
    return false;
  }

  *frame = rx_queue[rx_tail];
  rx_tail = (rx_tail + 1U) % RX_QUEUE_SIZE;
  return true;
}

void can_bus_get_status(can_bus_status_t *status)
{
  const uint32_t esr = CAN2->ESR;

  status->tx_error_count = (uint8_t)((esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos);
  status->rx_error_count = (uint8_t)((esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos);
  status->error_passive = (esr & CAN_ESR_EPVF) != 0U;
  status->bus_off = (esr & CAN_ESR_BOFF) != 0U;
  status->rx_frames_lost = rx_frames_lost;
}

void CAN2_RX0_IRQHandler(void)
{
  HAL_CAN_IRQHandler(&hcan2);
}

/* Called by HAL_CAN_IRQHandler when FIFO0 holds frames. */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
  CAN_RxHeaderTypeDef header;
  uint8_t data[8];

  while (HAL_CAN_GetRxFifoFillLevel(hcan, CAN_RX_FIFO0) > 0U)
  {
    if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &header, data) != HAL_OK)
    {
      return;
    }

    const uint32_t next_head = (rx_head + 1U) % RX_QUEUE_SIZE;
    if (next_head == rx_tail)
    {
      rx_frames_lost++;
      continue;
    }

    can_frame_t *frame = &rx_queue[rx_head];
    frame->id = (uint16_t)header.StdId;
    frame->length = (uint8_t)header.DLC;
    for (uint32_t i = 0U; i < sizeof(frame->data); i++)
    {
      frame->data[i] = data[i];
    }
    rx_head = next_head;
  }
}

/* An exact bit rate is required; stop if PCLK1 is not a multiple of 8 MHz. */
static uint32_t can_bus_prescaler(void)
{
  const uint32_t quantum_hz = CAN_BITRATE * CAN_TQ_PER_BIT;
  const uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

  if ((pclk1 % quantum_hz) != 0U)
  {
    Error_Handler();
  }
  return pclk1 / quantum_hz;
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
