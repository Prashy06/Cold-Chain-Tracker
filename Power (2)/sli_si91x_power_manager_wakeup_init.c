#include <stdio.h>
#include <stdbool.h>

#include "sl_si91x_power_manager.h"
#include "sl_si91x_power_manager_wakeup_handler.h"
#include "rsi_ds_timer.h"
#include "rsi_time_period.h"
#include "rsi_power_save.h"
#include "sl_si91x_deep_sleep_config.h"

#define NVIC_DS_TIMER NPSS_MCU_INTR_IRQn

void IRQ027_Handler(void)
{
  if (NPSS_INTR_STATUS_REG & NPSS_TO_MCU_WAKEUP_INTR) {
    RSI_DST_TimerIntrClear();
  }
}

sl_status_t sl_si91x_power_manager_wakeup_init(void)
{
  RSI_PS_NpssPeriPowerUp(SLPSS_PWRGATE_ULP_MCURTC | SLPSS_PWRGATE_ULP_TIMEPERIOD);
  RSI_PS_PowerSupplyEnable(POWER_ENABLE_DEEPSLEEP_TIMER);
  RSI_TIMEPERIOD_TimerClkSel(TIME_PERIOD, 0x003E7FFF);
  RSI_DST_DurationSet((uint32_t)COLD_CHAIN_SLEEP_SECONDS * 1000000UL);

  sl_status_t status = sl_si91x_power_manager_set_wakeup_sources(SL_SI91X_POWER_MANAGER_DST_WAKEUP, true);
  if (status != SL_STATUS_OK) {
    return status;
  }

  RSI_DST_IntrUnMask();
  NVIC_EnableIRQ(NVIC_DS_TIMER);

  return SL_STATUS_OK;
}
