/**
  * @file    bm77.c
  * @brief   Microchip BM77 Bluetooth module on UART5 (PC12 TX, PD2 RX), 8N1, no flow control.
  *          Pins and clocks are configured in HAL_UART_MspInit (stm32f1xx_hal_msp.c).
  *
  * Baud rate: the BM77 runs from a 16 MHz crystal, so its "115200" is really 117647
  * (+2.1 %, data sheet table 4-5). UART5 is set to the rate the module really sends,
  * not the nominal one: PCLK1 24 MHz / (16 * 117647) = 12.75 -> BRR 12 + 12/16, exact.
  * Our own 115200 would be 115385, 1.9 % away from the module, too close to the limit.
  *
  * Control pins: PA0 -> RST_N (pin 19), PC0 -> P20 (pin 16), both push-pull, module and MCU are 3.3 V.
 * The operating mode is read by the BM77 only at reset: P20/P24/EAN = H/H/L normal,
 * L/H/L write EEPROM (test) mode. P24 and EAN are left to the module's internal pulls.
 *
 * TX: blocking HAL_UART_Transmit (the console is blocking as well).
  * RX: RXNE interrupt -> ring buffer -> bm77_poll() in the main loop.
  *
  * bm77_poll() passes every received byte to app_link.c (phone app protocol) and prints what arrived:
  *   monitor on:  hex + text in lines of up to 16 bytes, a line is closed after 20 ms of silence;
  *                manual-pattern packets (AA ...) with a good checksum are decoded as events.
  *   bridge on:   the bytes as they are (text from a phone terminal app).
  */
#include "bm77.h"
#include "app_link.h"
#include "main.h"
#include "serial.h"
#include <string.h>

#define BM77_TX_TIMEOUT_MS   100U
#define BM77_IRQ_PRIORITY    4U     /* same as the console UART, above CAN (5) */
#define RX_BUFFER_SIZE       256U   /* power of two */

#define RESET_PULSE_MS       10U    /* data sheet: at least 63 ns; 10 ms is plenty and harmless */

#define RST_PORT             GPIOA
#define RST_PIN              GPIO_PIN_0
#define P20_PORT             GPIOC
#define P20_PIN              GPIO_PIN_0

#define LINE_BYTES           16U
#define LINE_IDLE_MS         20U

#define PACKET_START         0xAAU
#define PACKET_MAX_PAYLOAD   64U    /* opcode + parameters kept for printing; longer ones are only counted */

/* Nominal rate (Microchip name) -> rate the BM77 really uses with its 16 MHz crystal. */
typedef struct
{
  uint32_t nominal;
  uint32_t actual;
} baud_entry_t;

static const baud_entry_t baud_table[] =
{
  {   9600U,   9615U },
  {  19200U,  19231U },
  {  38400U,  38462U },
  {  57600U,  57145U },
  { 115200U, 117647U },
  { 230400U, 231884U },
  { 460800U, 457143U },
};

#define BAUD_COUNT  (sizeof(baud_table) / sizeof(baud_table[0]))

typedef enum
{
  PKT_WAIT_START,
  PKT_LEN_HI,
  PKT_LEN_LO,
  PKT_PAYLOAD,
  PKT_CHECKSUM
} packet_state_t;

static UART_HandleTypeDef huart5;

static volatile uint8_t  rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;
static volatile uint32_t rx_dropped;
static volatile uint32_t rx_errors;
static volatile uint32_t rx_bytes;

static uint32_t tx_bytes;
static uint32_t nominal_baud;
static uint32_t actual_baud;
static bool     monitor_on;
static bool     bridge_on;
static bm77_mode_t mode_now;

/* monitor line being collected */
static uint8_t  line_data[LINE_BYTES];
static uint32_t line_length;
static uint32_t line_last_ms;

/* packet decoder */
static packet_state_t pkt_state;
static uint16_t pkt_length;
static uint16_t pkt_received;
static uint8_t  pkt_sum;
static uint8_t  pkt_payload[PACKET_MAX_PAYLOAD];
static uint32_t pkt_good;
static uint32_t pkt_bad;

static void uart_start(uint32_t baud);
static void pins_init(void);
static void line_flush(void);
static void packet_byte(uint8_t byte);
static void packet_print(void);

void bm77_init(void)
{
  nominal_baud = BM77_DEFAULT_BAUD;
  actual_baud = 0U;
  for (size_t i = 0U; i < BAUD_COUNT; i++)
  {
    if (baud_table[i].nominal == nominal_baud)
    {
      actual_baud = baud_table[i].actual;
    }
  }

  monitor_on = false;  /* the phone app talks over the link; "bt mon on" shows the traffic */
  bridge_on = false;
  line_length = 0U;
  pkt_state = PKT_WAIT_START;

  uart_start(actual_baud);
  pins_init();
  bm77_reset(BM77_MODE_NORMAL);
}

/* RST_N low (module held in reset) and P20 high before the pins become outputs. */
static void pins_init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();

  HAL_GPIO_WritePin(RST_PORT, RST_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(P20_PORT, P20_PIN, GPIO_PIN_SET);

  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  gpio.Pin = RST_PIN;
  HAL_GPIO_Init(RST_PORT, &gpio);
  gpio.Pin = P20_PIN;
  HAL_GPIO_Init(P20_PORT, &gpio);
}

void bm77_reset(bm77_mode_t mode)
{
  HAL_GPIO_WritePin(RST_PORT, RST_PIN, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(P20_PORT, P20_PIN, (mode == BM77_MODE_EEPROM) ? GPIO_PIN_RESET : GPIO_PIN_SET);
  HAL_Delay(RESET_PULSE_MS);

  /* forget half-received data from before the reset */
  rx_tail = rx_head;
  line_length = 0U;
  pkt_state = PKT_WAIT_START;
  mode_now = mode;

  HAL_GPIO_WritePin(RST_PORT, RST_PIN, GPIO_PIN_SET);
}

static void uart_start(uint32_t baud)
{
  HAL_NVIC_DisableIRQ(UART5_IRQn);

  huart5.Instance = UART5;
  huart5.Init.BaudRate = baud;
  huart5.Init.WordLength = UART_WORDLENGTH_8B;
  huart5.Init.StopBits = UART_STOPBITS_1;
  huart5.Init.Parity = UART_PARITY_NONE;
  huart5.Init.Mode = UART_MODE_TX_RX;
  huart5.Init.HwFlowCtl = UART_HWCONTROL_NONE;   /* UART5 has no RTS/CTS anyway */
  huart5.Init.OverSampling = UART_OVERSAMPLING_16;

  if (HAL_UART_Init(&huart5) != HAL_OK)
  {
    Error_Handler();
  }

  rx_head = 0U;
  rx_tail = 0U;

  __HAL_UART_ENABLE_IT(&huart5, UART_IT_RXNE);
  HAL_NVIC_SetPriority(UART5_IRQn, BM77_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(UART5_IRQn);
}

bool bm77_set_baud(uint32_t nominal)
{
  for (size_t i = 0U; i < BAUD_COUNT; i++)
  {
    if (baud_table[i].nominal == nominal)
    {
      nominal_baud = nominal;
      actual_baud = baud_table[i].actual;
      uart_start(actual_baud);
      return true;
    }
  }
  return false;
}

void bm77_send(const uint8_t *data, size_t length)
{
  if (length == 0U)
  {
    return;
  }
  (void)HAL_UART_Transmit(&huart5, data, (uint16_t)length, BM77_TX_TIMEOUT_MS);
  tx_bytes += (uint32_t)length;
}

/*
 * Packet: AA, LENGTH (2 bytes, opcode + parameters), OPCODE, PARAMETERS, CHECKSUM.
 * Checksum: LENGTH + OPCODE + PARAMETERS + CHECKSUM must be 0 in the low byte.
 */
void bm77_send_command(uint8_t opcode, const uint8_t *params, size_t param_length)
{
  uint8_t header[4];
  const uint16_t length = (uint16_t)(param_length + 1U);
  uint8_t sum;

  header[0] = PACKET_START;
  header[1] = (uint8_t)(length >> 8);
  header[2] = (uint8_t)length;
  header[3] = opcode;

  sum = (uint8_t)(header[1] + header[2] + header[3]);
  for (size_t i = 0U; i < param_length; i++)
  {
    sum = (uint8_t)(sum + params[i]);
  }
  sum = (uint8_t)(0U - sum);

  bm77_send(header, sizeof(header));
  bm77_send(params, param_length);
  bm77_send(&sum, 1U);

  if (monitor_on)
  {
    serial_printf("BT tx: AA %02X %02X %02X", header[1], header[2], opcode);
    for (size_t i = 0U; i < param_length; i++)
    {
      serial_printf(" %02X", params[i]);
    }
    serial_printf(" %02X\r\n", sum);
  }
}

void bm77_set_monitor(bool on)
{
  monitor_on = on;
}

void bm77_set_bridge(bool on)
{
  line_flush();
  bridge_on = on;
}

bool bm77_bridge_active(void)
{
  return bridge_on;
}

void bm77_get_status(bm77_status_t *status)
{
  status->nominal_baud = nominal_baud;
  status->actual_baud = actual_baud;
  status->rx_bytes = rx_bytes;
  status->tx_bytes = tx_bytes;
  status->rx_dropped = rx_dropped;
  status->rx_errors = rx_errors;
  status->packets = pkt_good;
  status->bad_checksums = pkt_bad;
  status->monitor = monitor_on;
  status->bridge = bridge_on;
  status->mode = mode_now;
}

void bm77_poll(uint32_t now)
{
  while (rx_tail != rx_head)
  {
    const uint8_t byte = rx_buffer[rx_tail];
    rx_tail = (rx_tail + 1U) % RX_BUFFER_SIZE;

    if (bridge_on)
    {
      const char text[2] = { (char)byte, '\0' };
      serial_write(text);
      continue;
    }

    if (monitor_on)
    {
      line_data[line_length++] = byte;
      line_last_ms = now;
      if (line_length == LINE_BYTES)
      {
        line_flush();
      }
    }
    packet_byte(byte);
    app_link_rx_byte(byte);   /* lines from the phone app */
  }

  if ((line_length > 0U) && ((now - line_last_ms) >= LINE_IDLE_MS))
  {
    line_flush();
  }
}

/* "BT rx: 41 42 0D 0A  |AB..|" */
static void line_flush(void)
{
  char text[LINE_BYTES + 1U];

  if (line_length == 0U)
  {
    return;
  }

  serial_write("BT rx:");
  for (uint32_t i = 0U; i < line_length; i++)
  {
    serial_printf(" %02X", line_data[i]);
    text[i] = ((line_data[i] >= 0x20U) && (line_data[i] <= 0x7EU)) ? (char)line_data[i] : '.';
  }
  text[line_length] = '\0';
  serial_printf("  |%s|\r\n", text);
  line_length = 0U;
}

static void packet_byte(uint8_t byte)
{
  switch (pkt_state)
  {
    case PKT_WAIT_START:
      if (byte == PACKET_START)
      {
        pkt_state = PKT_LEN_HI;
      }
      break;

    case PKT_LEN_HI:
      pkt_length = (uint16_t)byte << 8;
      pkt_sum = byte;
      pkt_state = PKT_LEN_LO;
      break;

    case PKT_LEN_LO:
      pkt_length |= byte;
      pkt_sum = (uint8_t)(pkt_sum + byte);
      pkt_received = 0U;
      pkt_state = (pkt_length == 0U) ? PKT_WAIT_START : PKT_PAYLOAD;
      break;

    case PKT_PAYLOAD:
      if (pkt_received < PACKET_MAX_PAYLOAD)
      {
        pkt_payload[pkt_received] = byte;
      }
      pkt_received++;
      pkt_sum = (uint8_t)(pkt_sum + byte);
      if (pkt_received == pkt_length)
      {
        pkt_state = PKT_CHECKSUM;
      }
      break;

    case PKT_CHECKSUM:
    default:
      pkt_sum = (uint8_t)(pkt_sum + byte);
      if (pkt_sum == 0U)
      {
        pkt_good++;
        if (monitor_on)
        {
          line_flush();
          packet_print();
        }
      }
      else
      {
        pkt_bad++;
      }
      pkt_state = PKT_WAIT_START;
      break;
  }
}

static void packet_print(void)
{
  const uint8_t opcode = pkt_payload[0];
  const uint16_t shown = (pkt_length < PACKET_MAX_PAYLOAD) ? pkt_length : PACKET_MAX_PAYLOAD;
  const char *name;

  switch (opcode)
  {
    case 0x80U: name = "Command_Complete";          break;
    case 0x81U: name = "Status_Report";             break;
    case 0x9AU: name = "Received_Transparent_Data"; break;
    default:    name = "event";                     break;
  }

  serial_printf("BT event %02X %s:", opcode, name);
  for (uint16_t i = 1U; i < shown; i++)
  {
    serial_printf(" %02X", pkt_payload[i]);
  }
  serial_printf("%s\r\n", (pkt_length > PACKET_MAX_PAYLOAD) ? " ..." : "");

  if ((opcode == 0x80U) && (pkt_length >= 3U))
  {
    serial_printf("         for command %02X, status %02X (%s)\r\n", pkt_payload[1], pkt_payload[2],
                  (pkt_payload[2] == 0U) ? "OK" : "error");
  }
}

/**
  * UART5 interrupt: move the received byte into the ring buffer.
  * Reading SR and then DR clears RXNE and the error flags (ORE, FE, NE).
  */
void UART5_IRQHandler(void)
{
  const uint32_t status = UART5->SR;

  if ((status & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE)) != 0U)
  {
    const uint8_t byte = (uint8_t)UART5->DR;

    if ((status & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) != 0U)
    {
      rx_errors++;
    }
    if ((status & USART_SR_RXNE) != 0U)
    {
      const uint32_t next_head = (rx_head + 1U) % RX_BUFFER_SIZE;

      rx_bytes++;
      if (next_head != rx_tail)
      {
        rx_buffer[rx_head] = byte;
        rx_head = next_head;
      }
      else
      {
        rx_dropped++;
      }
    }
  }
}
