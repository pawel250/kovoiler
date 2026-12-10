/**
  * @file    serial.c
  * @brief   Console on UART4 (PC10 TX, PC11 RX), 115200 8N1.
  *          Pins and clocks are configured in HAL_UART_MspInit (stm32f1xx_hal_msp.c).
  */
#include "serial.h"
#include "main.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SERIAL_BAUDRATE       115200U
#define SERIAL_TX_TIMEOUT_MS  100U
#define SERIAL_PRINTF_MAX     128U

static UART_HandleTypeDef huart4;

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
