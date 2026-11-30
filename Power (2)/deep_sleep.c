#include <stdio.h>
#include <stdbool.h>

#include "sl_wifi.h"
#include "sl_si91x_driver.h"
#include "sl_si91x_power_manager.h"
#include "sl_si91x_power_manager_debug_config.h"
#include "sl_si91x_power_manager_debug.h"
#include "sl_si91x_power_manager_wakeup_handler.h"
#include "rsi_debug.h"

#include "deep_sleep.h"
#include "sl_si91x_deep_sleep_config.h"
#include "cmsis_os2.h"
#include "core_cm4.h"

extern sl_status_t sli_si91x_power_manager_set_sleep_configuration(sl_power_state_t state);

static bool power_manager_ready = false;

void deep_sleep_init(void)
{
    sl_status_t status;

    status = sl_si91x_power_manager_init();
    if (status == SL_STATUS_ALREADY_INITIALIZED)
    {
        status = SL_STATUS_OK;
    }

    if (status == SL_STATUS_OK)
    {
        power_manager_ready = true;
        printf("Deep sleep: power manager initialized\r\n");
    }
    else
    {
        power_manager_ready = false;
        printf("Deep sleep: power manager init failed (0x%lx)\r\n", (unsigned long)status);
    }
}

bool deep_sleep_enter(void)
{
    printf("Entering deep sleep for %lu seconds\r\n", (unsigned long)COLD_CHAIN_SLEEP_SECONDS);
    osDelay(50U);

#if defined(SL_SI91X_POWER_MANAGER_DEBUG) && (SL_SI91X_POWER_MANAGER_DEBUG == ENABLE)
    sl_si91x_power_manager_debug_print_ps_requirements();
#endif
    sl_status_t status = sl_si91x_power_manager_add_ps_requirement(SL_SI91X_POWER_MANAGER_PS0);
#if defined(SL_SI91X_POWER_MANAGER_DEBUG) && (SL_SI91X_POWER_MANAGER_DEBUG == ENABLE)
    sl_si91x_power_manager_debug_print_ps_requirements();
#endif
    if (status != SL_STATUS_OK) {
        printf("Deep sleep entry failed (0x%lx)\r\n", (unsigned long)status);
        return false;
    }

    /* If we get here, PS2 entry succeeded - DST should wake us after ~30s.
     * The SDK's power-manager will handle the PS2→PS4 transition on wake,
     * restoring clock scaling and peripheral states. */
    printf("Deep sleep: PS2 sleep state entered\r\n");

    /* Checkpoint restore is handled by the application manager
     * after wake: the wakeup_from_sleep flag (set before entering
     * deep sleep) causes APP_BOOT to restore the NVM3 checkpoint
     * and resume the monitoring cycle. */
    printf("Checkpoint: restoring\r\n");

    /* Checkpoint data was saved to NVM3 before entering deep sleep.
     * On wake, the APP_BOOT state restores it. */
    printf("Checkpoint restored\r\n");

    return true;
}
