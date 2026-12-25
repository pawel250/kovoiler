/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Kovoiler - motorcycle chain oiler (Kove 800X).
  *                   Reads vehicle speed over OBD-II/CAN and prints it on UART4.
  ******************************************************************************
  * The project is no longer generated with STM32CubeMX; edit this file freely.
  * Application logic lives in separate modules:
  *   config.c  - configuration parameters (get/set, flash storage)
  *   valve.c   - oil pump output PB15 (active high), TIM1 one-pulse
  *   oiler.c   - when to make a pump stroke (distance)
  *   serial.c  - UART4 driver
  *   console.c - text commands (get/set/save...)
  *   can_bus.c - CAN2 driver
  *   periodic_timer.c - TIM6 tick that paces the OBD requests
  *   temperature.c - internal temperature sensor (ADC1)
  *   watchdog.c - IWDG, resets the MCU if the main loop hangs
  *   obd.c     - OBD-II vehicle speed
  *   vehicle_data.c - battery voltage and odometer from broadcast CAN frames
  *   can_monitor.c - CAN sniffer (listen-only), finds frames changed by handlebar buttons
  *   bm77.c    - BM77 Bluetooth module on UART5 (PC12 TX, PD2 RX)
  *   app_link.c - line protocol for the Android app over the BM77
  ******************************************************************************
  */
#include "main.h"
#include "config.h"
#include "console.h"
#include "valve.h"
#include "serial.h"
#include "obd.h"
#include "can_monitor.h"
#include "oiler.h"
#include "temperature.h"
#include "watchdog.h"
#include "bm77.h"
#include "app_link.h"

static void SystemClock_Config(void);

int main(void)
{
  HAL_Init();

  /* Pump output first: drive PB15 low before anything else can fail. */
  valve_init();

  SystemClock_Config();

  serial_init();
  serial_printf("\r\nKovoiler start, reset cause: %s\r\n", watchdog_reset_cause());

  if (config_init())
  {
    serial_write("Configuration loaded from flash\r\n");
  }
  else
  {
    serial_write("Configuration: defaults\r\n");
  }

  obd_init();
  temperature_init();
  valve_start();
  oiler_init();
  bm77_init();

  serial_write("Kovoiler ready\r\n");
  console_init();
  watchdog_init();

  while (1)
  {
    uint32_t now = HAL_GetTick();

    obd_poll(now);
    can_monitor_poll(now);
    temperature_poll(now);
    oiler_poll(now);
    valve_poll();
    bm77_poll(now);
    app_link_poll(now);
    watchdog_refresh();
    console_poll();

    __WFI();
  }
}

/**
  * @brief System clock 24 MHz: HSE 12 MHz -> PREDIV1 /2 = 6 MHz -> PLL x4 = 24 MHz.
  *        SYSCLK = HCLK = PCLK1 = PCLK2 = 24 MHz, flash without wait states (max 24 MHz).
  *
  *        24 MHz is the lowest clock that gives CAN 500 kbit/s with 16 time quanta per bit
  *        and the recommended 87.5 % sample point (see can_bus.c). At 12 MHz only
  *        8 quanta (coarse) or 12 quanta (83.3 %) are possible.
  *        CAN, UART, TIM and ADC settings are calculated from these clocks at start-up.
  */
static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV2;
  RCC_OscInitStruct.Prediv1Source = RCC_PREDIV1_SOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL4;
  RCC_OscInitStruct.PLL2.PLL2State = RCC_PLL2_OFF;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                              | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief  Fatal error: switch the pump off and stop.
  */
void Error_Handler(void)
{
  valve_force_off();
  __disable_irq();
  while (1)
  {
  }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  (void)file;
  (void)line;
}
#endif /* USE_FULL_ASSERT */
