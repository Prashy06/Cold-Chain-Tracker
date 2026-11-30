#include <stdio.h>
#include "cmsis_os2.h"
#include "Application/application_manager.h"

/*
 * Cold Chain Tracker test application
 *
 * First goal:
 * Prove that app_init() is being executed
 * and that the FreeRTOS application thread runs.
 */

static void cold_chain_thread(void *argument)
{
    (void)argument;

    printf("\r\n");
    printf("================================\r\n");
    printf("   COLD CHAIN TRACKER STARTED\r\n");
    printf("================================\r\n");

    application_manager_init();

    while (1)
    {
        application_manager_run();
        osDelay(100); /* Poll state machine every 100 ms */
    }
}

static const osThreadAttr_t cold_chain_thread_attributes = {
    .name = "cold_chain",
    .attr_bits = 0,
    .cb_mem = NULL,
    .cb_size = 0,
    .stack_mem = NULL,
    .stack_size = 4096,
    .priority = osPriorityLow,
    .tz_module = 0,
    .reserved = 0
};

void app_init(void)
{
    printf("\r\n");
    printf("APP_INIT CALLED\r\n");

    osThreadId_t thread_id =
        osThreadNew(cold_chain_thread,
                    NULL,
                    &cold_chain_thread_attributes);

    if (thread_id == NULL)
    {
        printf("ERROR: Failed to create Cold Chain thread!\r\n");
        return;
    }

    printf("Cold Chain thread created successfully\r\n");
}
