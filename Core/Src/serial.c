/**
  * @file    serial.c
  * @brief   UART4 (PC10 TX, PC11 RX), 1 Mbit/s 8N1.
  *          Pins and clocks are configured in HAL_UART_MspInit (stm32f1xx_hal_msp.c).
  *
  * TX: blocking HAL_UART_Transmit.
  * RX: RXNE interrupt -> ring buffer -> serial_read_char() in the main loop.
  *     At 1 Mbit/s a byte arrives every 10 us, so RX must not depend on the main loop,
  *     and the UART interrupt has a higher priority than CAN (a CAN interrupt that drains
  *     the FIFO must not delay it long enough for an overrun).
  *
  * Baud rate: PCLK1 24 MHz / (16 * 1 Mbit/s) = 1.5 -> BRR mantissa 1, fraction 8/16,
  * exactly 1 Mbit/s. The USB-UART adapter must support 1 Mbit/s (FT232, CP2102, CH340 do).
  */
#include "serial.h"
#include "main.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SERIAL_BAUDRATE       1000000U
#define SERIAL_TX_TIMEOUT_MS  100U
#define SERIAL_PRINTF_MAX     128U
#define SERIAL_IRQ_PRIORITY   4U   /* above CAN (5) */

#define RX_BUFFER_SIZE        128U   /* power of two */

static UART_HandleTypeDef huart4;

/* Ring buffer: written only by the interrupt (head), read only by the main loop (tail). */
static volatile uint8_t  rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;

void serial_init(void)
{
  huart4.Instance = UART4;
  huart4.Init.BaudRate = SERIAL_BAUDRATE;
  huart4.Init.WordLength = UART_WORDLENGTH_8B;
  huart4.Init.StopBits = UART_STOPBITS_1;
  huart4.Init.Parity = UART_PARITY_NONE;
  huart4.Init.Mode = UART_MODE_TX_RX;
  huart4.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart4.Init.OverSampling = UART_OVERSAMPLING_16;

  if (HAL_UART_Init(&huart4) != HAL_OK)
  {
    Error_Handler();
  }

  rx_head = 0U;
  rx_tail = 0U;

  __HAL_UART_ENABLE_IT(&huart4, UART_IT_RXNE);
  HAL_NVIC_SetPriority(UART4_IRQn, SERIAL_IRQ_PRIORITY, 0U);
  HAL_NVIC_EnableIRQ(UART4_IRQn);
}

void serial_write(const char *text)
{
  (void)HAL_UART_Transmit(&huart4, (const uint8_t *)text, (uint16_t)strlen(text), SERIAL_TX_TIMEOUT_MS);
}

void serial_printf(const char *format, ...)
{
  char buffer[SERIAL_PRINTF_MAX];
  va_list args;

  va_start(args, format);
  (void)vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);

  serial_write(buffer);
}

bool serial_read_char(char *c)
{
  if (rx_tail == rx_head)
  {
    return false;
  }

  *c = (char)rx_buffer[rx_tail];
  rx_tail = (rx_tail + 1U) % RX_BUFFER_SIZE;
  return true;
}

/**
  * UART4 interrupt: move the received byte into the ring buffer.
  * Reading SR and then DR clears RXNE and also the overrun flag (ORE).
  * When the buffer is full the byte is dropped.
  */
void UART4_IRQHandler(void)
{
  const uint32_t status = UART4->SR;

  if ((status & (USART_SR_RXNE | USART_SR_ORE)) != 0U)
  {
    const uint8_t byte = (uint8_t)UART4->DR;
    const uint32_t next_head = (rx_head + 1U) % RX_BUFFER_SIZE;

    if (next_head != rx_tail)
    {
      rx_buffer[rx_head] = byte;
      rx_head = next_head;
    }
  }
}
