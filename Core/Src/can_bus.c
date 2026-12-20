/**
  * @file    can_bus.c
  * @brief   CAN2 driver (PB12 RX, PB13 TX), 500 kbit/s, normal or listen-only mode.
  *          Pins and clocks are configured in HAL_CAN_MspInit (stm32f1xx_hal_msp.c).
  *
  * Bit timing: 16 time quanta per bit, 1 (sync) + 13 (BS1) + 2 (BS2),
  * sample point 14/16 = 87.5 % (CiA recommendation for 500 kbit/s),
  * resynchronisation jump width 2 tq. The prescaler follows from PCLK1:
  *   prescaler = PCLK1 / (500 kbit/s * 16)   e.g. 24 MHz -> 3, 32 MHz -> 4
  *
  * Reception: the RX FIFO0 interrupt copies frames into a queue,
  * can_bus_receive() takes them out in the main loop. The queue is sized for the
  * monitor: a fully loaded 500 kbit/s bus carries up to ~4000 frames/s, so 128 frames
  * cover ~30 ms of main loop delay (e.g. blocking serial output).
  *
  * Normal mode: filter bank 14 passes standard data frames with the given ID/mask (OBD
 * responses), bank 15 in 16-bit list mode passes up to 4 more standard IDs (broadcast
 * frames read without asking, see vehicle_data.c).
  * Transmission: automatic retransmission is on, so a frame that loses
  * arbitration or hits a bus error is sent again by the hardware. If nobody
  * acknowledges it (ECU off) it would be repeated forever, so the caller
  * cancels it with can_bus_abort_pending() after its timeout.
  *
  * Listen-only mode (monitor): bxCAN silent mode (CAN_BTR.SILM). The controller only
  * receives; its TX line stays recessive, so it sends no ACK, no error frames and no data.
  * The filter passes everything (mask 0).
  */
#include "can_bus.h"
#include "main.h"

/* On STM32F105 filter banks 0..13 belong to CAN1, 14..27 to CAN2. */
#define CAN2_FIRST_FILTER_BANK  14U

/* In 32-bit filter scale the standard ID sits in bits 31..21 (i.e. bits 15..5 of the high half).
 * In 16-bit scale it sits in bits 15..5 too; RTR (bit 4) and IDE (bit 3) = 0: standard data frame. */
#define FILTER_STD_ID(id)       ((uint32_t)(id) << 5U)
#define FILTER_MATCH_IDE_RTR    0x0006U   /* low half: require IDE = 0 (standard) and RTR = 0 (data) */

#define CAN_BITRATE             500000U
#define CAN_TQ_PER_BIT          16U       /* 1 + 13 + 2 */

#define CAN_RX_IRQ_PRIORITY     5U
#define RX_QUEUE_SIZE           128U      /* power of two */

static CAN_HandleTypeDef hcan2;

/* Filter for normal mode, kept for the return from listen-only mode. */
static uint16_t normal_accept_id;
static uint16_t normal_accept_mask;
static uint16_t normal_extra_ids[CAN_BUS_MAX_EXTRA_IDS];
static uint32_t normal_extra_count;
static bool     listen_only;

/* Queue: written only by the interrupt (head), read only by the main loop (tail). */
static can_frame_t       rx_queue[RX_QUEUE_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;
static volatile uint32_t rx_frames;
static volatile uint32_t rx_frames_lost;
static volatile uint32_t rx_fifo_overruns;

static void can_bus_start(bool silent);
static void can_bus_configure_filter(uint32_t bank, uint32_t mode, uint32_t scale,
                                     uint32_t id_high, uint32_t id_low,
                                     uint32_t mask_high, uint32_t mask_low, bool active);
static void can_bus_configure_extra_filter(void);
static uint32_t can_bus_prescaler(void);

void can_bus_init(uint16_t accept_id, uint16_t accept_mask,
                  const uint16_t *extra_ids, uint32_t extra_count)
{
  normal_accept_id = accept_id;
  normal_accept_mask = accept_mask;
  normal_extra_count = (extra_count > CAN_BUS_MAX_EXTRA_IDS) ? CAN_BUS_MAX_EXTRA_IDS : extra_count;
  for (uint32_t i = 0U; i < normal_extra_count; i++)
  {
    normal_extra_ids[i] = extra_ids[i];
  }

  HAL_NVIC_SetPriority(CAN2_RX0_IRQn, CAN_RX_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(CAN2_RX0_IRQn);

  can_bus_start(false);
}

void can_bus_set_listen_only(bool enable)
{
  if (enable == listen_only)
  {
    return;
  }

  can_bus_abort_pending();
  if (HAL_CAN_Stop(&hcan2) != HAL_OK)
  {
    Error_Handler();
  }

  can_bus_start(enable);
}

bool can_bus_is_listen_only(void)
{
  return listen_only;
}

bool can_bus_send(const can_frame_t *frame)
{
  CAN_TxHeaderTypeDef header = {0};
  uint32_t mailbox;

  if (listen_only)
  {
    return false;
  }

  if (frame->extended)
  {
    header.ExtId = frame->id;
    header.IDE = CAN_ID_EXT;
  }
  else
  {
    header.StdId = frame->id;
    header.IDE = CAN_ID_STD;
  }
  header.RTR = frame->remote ? CAN_RTR_REMOTE : CAN_RTR_DATA;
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
  status->listen_only = listen_only;
  status->rx_frames = rx_frames;
  status->rx_frames_lost = rx_frames_lost;
  status->rx_fifo_overruns = rx_fifo_overruns;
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

    rx_frames++;

    const uint32_t next_head = (rx_head + 1U) % RX_QUEUE_SIZE;
    if (next_head == rx_tail)
    {
      rx_frames_lost++;
      continue;
    }

    can_frame_t *frame = &rx_queue[rx_head];
    frame->extended = (header.IDE == CAN_ID_EXT);
    frame->id = frame->extended ? header.ExtId : header.StdId;
    frame->remote = (header.RTR == CAN_RTR_REMOTE);
    frame->length = (uint8_t)((header.DLC > 8U) ? 8U : header.DLC);
    frame->time_ms = HAL_GetTick();
    for (uint32_t i = 0U; i < sizeof(frame->data); i++)
    {
      frame->data[i] = frame->remote ? 0U : data[i];
    }
    rx_head = next_head;
  }
}

/* Called by HAL_CAN_IRQHandler on errors; only the FIFO0 overrun is enabled. */
void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan)
{
  if ((hcan->ErrorCode & HAL_CAN_ERROR_RX_FOV0) != 0U)
  {
    rx_fifo_overruns++;
  }
  (void)HAL_CAN_ResetError(hcan);
}

/* (Re)initialise and start CAN2. The controller must be stopped (or never started). */
static void can_bus_start(bool silent)
{
  hcan2.Instance = CAN2;
  hcan2.Init.Prescaler = can_bus_prescaler();
  hcan2.Init.TimeSeg1 = CAN_BS1_13TQ;
  hcan2.Init.TimeSeg2 = CAN_BS2_2TQ;
  hcan2.Init.SyncJumpWidth = CAN_SJW_2TQ;
  hcan2.Init.Mode = silent ? CAN_MODE_SILENT : CAN_MODE_NORMAL;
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

  if (silent)
  {
    /* mask 0: every frame passes; the list bank is not needed */
    can_bus_configure_filter(CAN2_FIRST_FILTER_BANK, CAN_FILTERMODE_IDMASK, CAN_FILTERSCALE_32BIT,
                             0U, 0U, 0U, 0U, true);
    can_bus_configure_filter(CAN2_FIRST_FILTER_BANK + 1U, CAN_FILTERMODE_IDLIST, CAN_FILTERSCALE_16BIT,
                             0U, 0U, 0U, 0U, false);
  }
  else
  {
    can_bus_configure_filter(CAN2_FIRST_FILTER_BANK, CAN_FILTERMODE_IDMASK, CAN_FILTERSCALE_32BIT,
                             FILTER_STD_ID(normal_accept_id), 0U,
                             FILTER_STD_ID(normal_accept_mask), FILTER_MATCH_IDE_RTR, true);
    can_bus_configure_extra_filter();
  }

  /* The controller is stopped, so the interrupt cannot write the queue now. */
  rx_tail = rx_head;
  listen_only = silent;

  if ((HAL_CAN_ActivateNotification(&hcan2, CAN_IT_RX_FIFO0_MSG_PENDING | CAN_IT_RX_FIFO0_OVERRUN) != HAL_OK) ||
      (HAL_CAN_Start(&hcan2) != HAL_OK))
  {
    Error_Handler();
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

static void can_bus_configure_filter(uint32_t bank, uint32_t mode, uint32_t scale,
                                     uint32_t id_high, uint32_t id_low,
                                     uint32_t mask_high, uint32_t mask_low, bool active)
{
  CAN_FilterTypeDef filter = {0};

  filter.FilterBank = bank;
  filter.SlaveStartFilterBank = CAN2_FIRST_FILTER_BANK;
  filter.FilterMode = mode;
  filter.FilterScale = scale;
  filter.FilterIdHigh = id_high;
  filter.FilterIdLow = id_low;
  filter.FilterMaskIdHigh = mask_high;
  filter.FilterMaskIdLow = mask_low;
  filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
  filter.FilterActivation = active ? ENABLE : DISABLE;

  if (HAL_CAN_ConfigFilter(&hcan2, &filter) != HAL_OK)
  {
    Error_Handler();
  }
}

/* Bank 15, 16-bit list mode: four standard IDs; unused slots repeat the first ID. */
static void can_bus_configure_extra_filter(void)
{
  uint32_t slot[CAN_BUS_MAX_EXTRA_IDS];

  for (uint32_t i = 0U; i < CAN_BUS_MAX_EXTRA_IDS; i++)
  {
    slot[i] = (normal_extra_count == 0U) ? 0U :
              FILTER_STD_ID(normal_extra_ids[(i < normal_extra_count) ? i : 0U]);
  }

  can_bus_configure_filter(CAN2_FIRST_FILTER_BANK + 1U, CAN_FILTERMODE_IDLIST, CAN_FILTERSCALE_16BIT,
                           slot[1], slot[0], slot[3], slot[2], normal_extra_count != 0U);
}
