/**
  * @file    watchdog.c
  * @brief   Independent watchdog (IWDG): resets the MCU if the main loop stops running.
  *
  * IWDG runs from the internal LSI oscillator, nominally 40 kHz but 30..60 kHz
  * over chips and temperature. With prescaler 64 and reload 1250:
  *   timeout = 1250 * 64 / LSI = 2.0 s nominal, 1.3 s .. 2.7 s worst case.
  * The longest blocking operations (flash page erase ~40 ms, "get" printing all
  * parameters ~50 ms) stay far below that.
  *
  * After a watchdog reset the valve output is low again (valve_init in main),
  * a pulse in progress is cut short.
  */
#include "watchdog.h"
#include "main.h"

#define WATCHDOG_PRESCALER  IWDG_PRESCALER_64
#define WATCHDOG_RELOAD     1250U

static IWDG_HandleTypeDef hiwdg;

void watchdog_init(void)
{
#ifdef DEBUG
  __HAL_DBGMCU_FREEZE_IWDG();   /* do not reset while stopped at a breakpoint */
#endif

  hiwdg.Instance = IWDG;
  hiwdg.Init.Prescaler = WATCHDOG_PRESCALER;
  hiwdg.Init.Reload = WATCHDOG_RELOAD;

  if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
  {
    Error_Handler();
  }
}

void watchdog_refresh(void)
{
  (void)HAL_IWDG_Refresh(&hiwdg);
}

const char *watchdog_reset_cause(void)
{
  const uint32_t flags = RCC->CSR;
  const char *cause;

  if ((flags & RCC_CSR_IWDGRSTF) != 0U)
  {
    cause = "watchdog";
  }
  else if ((flags & RCC_CSR_SFTRSTF) != 0U)
  {
    cause = "software";
  }
  else if ((flags & RCC_CSR_PORRSTF) != 0U)
  {
    cause = "power-on";
  }
  else if ((flags & RCC_CSR_PINRSTF) != 0U)
  {
    cause = "reset pin";
  }
  else
  {
    cause = "other";
  }

  RCC->CSR |= RCC_CSR_RMVF;   /* clear the flags for the next reset */
  return cause;
}
