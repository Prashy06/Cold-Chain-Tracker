#include <stdio.h>

#include "sl_status.h"
#include "sl_si91x_power_manager.h"
#include "rsi_ds_timer.h"
#include "rsi_power_save.h"
#include "rsi_time_period.h"

#define WAKEUP_TIMER_SECONDS 30U
#define NVIC_DS_TIMER        NPSS_MCU_INTR_IRQn
#define TIME_PERIOD_CLK_SEL  0x003E7FFFUL

sl_status_t sleep_config_init(void)
{
    sl_status_t status;
    rsi_error_t err;

    printf("\r\n=== STARTING PS2/DST CONFIGURATION ===\r\n");

    /* [1] power manager initialization */
    status = sl_si91x_power_manager_init();
    printf("[1] power_manager_init() -> 0x%04lX\r\n", (unsigned long)status);
    if (status != SL_STATUS_OK) return status;

    /* [2] NPSS RTC/time-period power-up */
    RSI_PS_NpssPeriPowerUp(SLPSS_PWRGATE_ULP_MCURTC | SLPSS_PWRGATE_ULP_TIMEPERIOD);
    printf("[2] RSI_PS_NpssPeriPowerUp(RTC | TIMEPERIOD) completed\r\n");

    /* [3] deep-sleep timer power supply enable */
    RSI_PS_PowerSupplyEnable(POWER_ENABLE_DEEPSLEEP_TIMER);
    printf("[3] RSI_PS_PowerSupplyEnable(DEEPSLEEP_TIMER) completed\r\n");

    /* [4] time-period clock configuration */
    err = RSI_TIMEPERIOD_TimerClkSel(TIME_PERIOD, TIME_PERIOD_CLK_SEL);
    printf("[4] RSI_TIMEPERIOD_TimerClkSel(0x%08lX) -> 0x%04lX\r\n", (unsigned long)TIME_PERIOD_CLK_SEL, (unsigned long)err);
    if (err != RSI_OK) return SL_STATUS_FAIL;

    /* [5] DST duration configuration */
    uint32_t duration_us = WAKEUP_TIMER_SECONDS * 1000000UL;
    RSI_DST_DurationSet(duration_us);
    printf("[5] RSI_DST_DurationSet(%lu us) completed, MCU_FSM_DEEP_SLEEP_DURATION_LSB_REG = %lu\r\n", 
            (unsigned long)duration_us, (unsigned long)MCU_FSM->MCU_FSM_DEEP_SLEEP_DURATION_LSB_REG);

    /* [6] DST wake-source registration */
    status = sl_si91x_power_manager_set_wakeup_sources(SL_SI91X_POWER_MANAGER_DST_WAKEUP, true);
    printf("[6] sl_si91x_power_manager_set_wakeup_sources(DST_WAKEUP, true) -> 0x%04lX\r\n", (unsigned long)status);
    printf("    MCU_FSM_SLEEP_CTRLS_AND_WAKEUP_MODE = 0x%08lX\r\n", (unsigned long)MCU_FSM->MCU_FSM_SLEEP_CTRLS_AND_WAKEUP_MODE);
    if (status != SL_STATUS_OK) return status;

    /* [7] Clear any stale pending DST/NPSS interrupts from previous wake */
    RSI_DST_TimerIntrClear();
    NVIC_ClearPendingIRQ(NVIC_DS_TIMER);
    printf("[7] Stale DST interrupt states cleared.\r\n");

    /* [7.5] DST interrupt unmask */
    RSI_DST_IntrUnMask();
    printf("[7.5] RSI_DST_IntrUnMask() completed.\r\n");

    /* [8] NVIC enable */
    NVIC_EnableIRQ(NVIC_DS_TIMER);
    printf("[8] NVIC_EnableIRQ(%d) completed.\r\n", NVIC_DS_TIMER);

    /* [9] RAM retention configuration */
    sl_power_ram_retention_config_t ram_retention = { 0 };
    ram_retention.configure_ram_banks = true;
    ram_retention.m4ss_ram_banks = 0x00;
    ram_retention.ulpss_ram_banks = 0x00;
    printf("[9] Configuring RAM retention:\r\n"
           "      m4ss_ram_banks (power down mask) = 0x%02lX\r\n"
           "      ulpss_ram_banks (power down mask) = 0x%02lX\r\n",
           (unsigned long)ram_retention.m4ss_ram_banks, (unsigned long)ram_retention.ulpss_ram_banks);
           
    status = sl_si91x_power_manager_configure_ram_retention(&ram_retention);
    printf("    sl_si91x_power_manager_configure_ram_retention() -> 0x%04lX\r\n", (unsigned long)status);
    if (status != SL_STATUS_OK) return status;

    /* [10] final RAM retention mode */
    uint32_t final_retention = MCU_FSM->MCU_FSM_SLEEP_CTRLS_AND_WAKEUP_MODE; 
    (void)final_retention; // Suppress unused variable warning
    printf("[10] Final RAM retention configured (status OK)\r\n");

    /* [11] completion of sleep_config_init() */
    printf("[11] sleep_config_init() completed successfully.\r\n=== END PS2/DST CONFIGURATION ===\r\n");

    return SL_STATUS_OK;
}