#include <stdio.h>
#include <stdbool.h>

#include "power_manager.h"
#include "sl_si91x_power_manager.h"
#include "sl_si91x_peripheral_gpio.h"
#include "sl_si91x_gpio.h"
#include "rsi_debug.h"
#include "rsi_ds_timer.h"
#include "rsi_power_save.h"
#include "rsi_rom_clks.h"
#include "Driver_USART.h"
#include "sl_wifi.h"
#include "sl_wifi_device.h"

/*
 * POWER PLACEHOLDER MODE
 * ----------------------
 * The SiWG917 Dev Kit is powered from its normal USB/external supply.
 * There is no supercapacitor or resistor divider connected yet, so the
 * power/energy module is a temporary placeholder that does not block
 * the application.
 *
 *   1 = placeholder: fixed energy-OK value, no ADC hardware used
 *   0 = real ADC measurement (supercapacitor via GPIO_30 divider)
 *
 * Set POWER_PLACEHOLDER_MODE to 0 when the supercapacitor ADC
 * measurement is wired up. The ADC path is kept intact below so the
 * feature can be enabled without redesign.
 */
#define POWER_PLACEHOLDER_MODE 1

#if POWER_PLACEHOLDER_MODE

#define WAKEUP_TIMER_SECONDS 30U
#define NVIC_DS_TIMER        NPSS_MCU_INTR_IRQn

void power_manager_init(void)
{
    printf("Power manager initialized (placeholder)\r\n");

    /* Initialize GPIO 15 as output for wake verification */
    sl_si91x_gpio_set_pin_direction(0, 15, GPIO_OUTPUT);
}

volatile uint32_t retention_diagnostic_state __attribute__((section(".data"))) = 0;
volatile uint32_t original_jump_cb_addr = 0;

/* Naked hook executed immediately after ROM bootloader */
void __attribute__((naked, section(".data.wake_hook"))) diagnostic_wake_hook(void) {
    /* 1. Update diagnostic state to 3 to prove ROM retention wake executed */
    __asm volatile(
        "ldr r0, =retention_diagnostic_state\n"
        "movs r1, #3\n"
        "str r1, [r0]\n"
    );

    /* 2. Minimal GPIO diagnostic pulse on M4 Port 0 Pin 15 */
    /* EGPIO_BASE = 0x46130000. PIN_CONFIG[15].BIT_LOAD_REG = 0x46130000 + (15*16) + 4 = 0x461300F4 */
    /* Note: If M4 clocks were completely wiped by PS2, this write might hard fault. 
       If it faults, state 3 above will still prove we reached here. */
    __asm volatile(
        "ldr r0, =0x461300F4\n"
        "movs r1, #1\n"
        "str r1, [r0]\n"
        "movs r1, #0\n"
        "str r1, [r0]\n"
    );

    /* 3. Jump to the original SDK callback (RSI_PS_RestoreCpuContext) */
    __asm volatile(
        "ldr r0, =original_jump_cb_addr\n"
        "ldr r1, [r0]\n"
        "bx r1\n"
    );
}

void power_manager_sleep_cycle(void)
{
    sl_status_t status;
    
    printf("\r\n=== POWER_MANAGER_SLEEP_CYCLE ENTRY ===\r\n");
    /* [1] function entry */
    printf("[1] function entry (retention state: %lu)\r\n", (unsigned long)retention_diagnostic_state);
    
    /* [2] current PS state/requirement */
    printf("[2] sl_si91x_power_manager_get_lowest_ps() -> %u\r\n", sl_si91x_get_lowest_ps());

    /* [3] GPIO preparation - removed as requested */
    printf("[3] GPIO preparation complete (disabled)\r\n");
    
    /* [4] PS3 requirement removal */
    sl_si91x_power_manager_remove_ps_requirement(SL_SI91X_POWER_MANAGER_PS3);
    printf("[4] PS3 requirement removed\r\n");
    
    retention_diagnostic_state = 1; // State 1: Reached PS2 preparation
    printf("[A] before PS2 requirement\r\n");

    /* Change the TASS reference clock to MHz RC (Official SDK prerequisite) */
    RSI_ChangeTassRefClock();
    printf("[A2] TASS reference clock changed to MHz RC\r\n");
    /* Step M4 clock down to ULP reference clock */
    RSI_CLK_M4SocClkConfig(M4CLK, M4_ULPREFCLK, 0);

    /* Minimal UART baud rate divider update for 20MHz */
    extern ARM_DRIVER_USART Driver_USART0;
    Driver_USART0.Control(ARM_USART_MODE_ASYNCHRONOUS | 
                          ARM_USART_DATA_BITS_8 | 
                          ARM_USART_PARITY_NONE | 
                          ARM_USART_STOP_BITS_1 | 
                          ARM_USART_FLOW_CONTROL_NONE, 115200);

    /* [4] Current state cleanup if necessary */
    sl_si91x_power_manager_remove_ps_requirement(SL_SI91X_POWER_MANAGER_PS3);
    printf("[4] PS3 requirement removed\r\n");
    
    retention_diagnostic_state = 1; // State 1: Reached PS0 preparation

    /* Change the TASS reference clock to MHz RC (Official SDK prerequisite) */
    RSI_ChangeTassRefClock();
    
    /* [A3] Wi-Fi power-save negotiation */
    extern bool device_initialized;
    if (device_initialized) {
        printf("Sequence: power-save API\r\n");
        sl_wifi_performance_profile_v2_t wifi_profile = {
            .profile = SL_WIFI_SYSTEM_DEEP_SLEEP_WITHOUT_RAM_RETENTION
        };
        status = sl_wifi_set_performance_profile_v2(&wifi_profile);
        printf("After Wi-Fi power-save negotiation: 0x%04lX\r\n", (unsigned long)status);

        if (status != SL_STATUS_OK) {
            printf("Error: sl_wifi_set_performance_profile_v2 failed. Aborting PS0.\r\n");
            return;
        }
    } else {
        printf("Wi-Fi not initialized. Skipping power-save negotiation.\r\n");
    }

    /* [5] PS0 requirement addition */
    printf("Sequence: PS0\r\n");
    sl_status_t ps_req_status = sl_si91x_power_manager_add_ps_requirement(SL_SI91X_POWER_MANAGER_PS0);
    
    printf("[B] after PS0 requirement. Status: 0x%04lX\r\n", (unsigned long)ps_req_status);
    printf("[5] PS0 requirement added. Lowest PS is now %u\r\n", sl_si91x_get_lowest_ps());
    
    /* [6] DST duration reload */
    RSI_DST_DurationSet(WAKEUP_TIMER_SECONDS * 1000000UL);
    printf("[6] DST duration reloaded\r\n");

    /* [7] DST wake-source registration */
    status = sl_si91x_power_manager_set_wakeup_sources(SL_SI91X_POWER_MANAGER_DST_WAKEUP, true);
    printf("[7] DST wake-source registration -> 0x%04lX\r\n", (unsigned long)status);
    
    /* [7.5] Clear any pending state before enabling interrupts */
    RSI_DST_TimerIntrClear();
    NVIC_ClearPendingIRQ(NVIC_DS_TIMER);
    printf("[7.5] Cleared pending DST interrupts\r\n");

    /* [8] interrupt unmask */
    RSI_DST_IntrUnMask();
    printf("[8] DST interrupt unmasked\r\n");

    /* [9] NVIC enable */
    NVIC_EnableIRQ(NVIC_DS_TIMER);
    printf("[9] NVIC enabled\r\n");

    /* DIAGNOSTICS BEFORE SLEEP */
    uint32_t fsm_sleep_ctrl = *(volatile uint32_t *)(0x24048100);
    uint32_t npss_intr_status = *(volatile uint32_t *)(0x1208000C);
    uint32_t mcu_wakeup_status = *(volatile uint32_t *)(0x24048138);
    uint32_t wake_jump_addr = *(volatile uint32_t *)(0x24061F28);
    extern void RSI_PS_RestoreCpuContext(void);

    printf("  MCU_FSM_SLEEP_CTRLS_AND_WAKEUP_MODE    : 0x%08lX\r\n", (unsigned long)fsm_sleep_ctrl);
    printf("  NPSS_INTR_STATUS                       : 0x%08lX\r\n", (unsigned long)npss_intr_status);
    printf("  MCU_FSM_WAKEUP_STATUS_REG              : 0x%08lX\r\n", (unsigned long)mcu_wakeup_status);
    printf("  RSI_WAKE_FROM_FLASH_JUMP_ADDR (memory) : 0x%08lX\r\n", (unsigned long)wake_jump_addr);
    printf("  RSI_PS_RestoreCpuContext address       : 0x%08lX\r\n", (unsigned long)RSI_PS_RestoreCpuContext);
    printf("  diagnostic_wake_hook address           : 0x%08lX\r\n", (unsigned long)diagnostic_wake_hook);

    /* [10] entry into sl_si91x_power_manager_sleep() */
    printf("[DST] Timer armed for 30 seconds\r\n");
    printf("[PS0] Entering deep sleep\r\n");
    printf("[10] Entering sl_si91x_power_manager_sleep()...\r\n");

    /* Block until wakeup source fires */
    sl_si91x_power_manager_sleep();
    
    /* Execution should not reach here in PS0 because the system resets on wake */
    printf("[ERROR] Execution returned from PS0 sleep! This should not happen.\r\n");
}

#else /* !POWER_PLACEHOLDER_MODE */

#include "sl_si91x_adc.h"
#include "sl_adc_instances.h"
#include "sl_si91x_adc_common_config.h"
#include "rsi_debug.h"

/*
 * Clock configuration for FIFO mode (PS4 power state).
 */
#define PS4_SOC_FREQ          180000000
#define SOC_PLL_REF_FREQUENCY 40000000
#define DVISION_FACTOR        0

/*
 * ADC sample configuration.
 *
 * These values must match the generated Channel 1 configuration
 * (config/sl_si91x_adc_init_channel_1_config.h).
 */
#define CHANNEL_SAMPLE_LENGTH 1023
#define ADC_MAX_OP_VALUE      4095
#define ADC_DATA_CLEAR        0xF7FF
#define ADC_SIGN_BIT          0x0800
#define VREF_VALUE            3.3f
#define ADC_PING_BUFFER       0x0000A000

static volatile bool data_sample_complete_flag = false;
static int16_t adc_output[CHANNEL_SAMPLE_LENGTH];
static bool adc_ok = false;
static float last_voltage = 0.0f;
static uint8_t adc_channel = SL_ADC_CHANNEL_1;

static void power_adc_callback(uint8_t channel, uint8_t event)
{
    if ((event == SL_INTERNAL_DMA) && (channel == adc_channel))
    {
        data_sample_complete_flag = true;
    }
}

void power_manager_init(void)
{
    sl_adc_clock_config_t adc_clock_config;
    sl_status_t status;

    /* The generated sl_adc_channel_config does not select a channel;
     * it must be set by the application (as in the SDK examples). */
    sl_adc_channel_config.channel = SL_ADC_CHANNEL_1;
    adc_channel                  = SL_ADC_CHANNEL_1;
    sl_adc_channel_config.rx_buf[adc_channel]            = adc_output;
    sl_adc_channel_config.chnl_ping_address[adc_channel] = ADC_PING_BUFFER;
    sl_adc_channel_config.chnl_pong_address[adc_channel] =
        ADC_PING_BUFFER + sl_adc_channel_config.num_of_samples[adc_channel];

    adc_clock_config.soc_pll_clock           = PS4_SOC_FREQ;
    adc_clock_config.soc_pll_reference_clock = SOC_PLL_REF_FREQUENCY;
    adc_clock_config.division_factor         = DVISION_FACTOR;

    /* Clock configuration is required for FIFO mode. */
    if (sl_adc_config.operation_mode == SL_ADC_FIFO_MODE)
    {
        status = sl_si91x_adc_configure_clock(&adc_clock_config);
        if (status != SL_STATUS_OK)
        {
            printf("Power manager: ADC clock config failed (0x%08lX)\r\n",
                   (unsigned long)status);
            return;
        }
    }

    status = sl_si91x_adc_init(sl_adc_channel_config, sl_adc_config, VREF_VALUE);

    /* trim_efuse inside ADC init changes the clock frequency; without
     * re-initializing the UART the console output becomes garbage. */
    DEBUGINIT();

    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC init failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_set_channel_configuration(sl_adc_channel_config, sl_adc_config);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC channel config failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_register_event_callback(power_adc_callback);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC callback registration failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    status = sl_si91x_adc_start(sl_adc_config);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC start failed (0x%08lX)\r\n",
               (unsigned long)status);
        return;
    }

    adc_ok = true;
    printf("Power manager initialized\r\n");
}

float power_manager_get_voltage(void)
{
    uint32_t sample_length;
    uint32_t sum;
    float average;
    sl_status_t status;

    if (!adc_ok)
    {
        printf("ADC test reading (ADC not started)\r\n");
        return 0.0f;
    }

    /* Non-blocking: if the DMA has not completed a sample set yet,
     * return the last known voltage. */
    if (!data_sample_complete_flag)
    {
        return last_voltage;
    }
    data_sample_complete_flag = false;

    status = sl_si91x_adc_read_data(sl_adc_channel_config, adc_channel);
    if (status != SL_STATUS_OK)
    {
        printf("Power manager: ADC read failed (0x%08lX)\r\n",
               (unsigned long)status);
        return last_voltage;
    }

    /* Convert the two's-complement FIFO samples to 12-bit values and
     * average them. */
    sample_length = sl_adc_channel_config.num_of_samples[adc_channel];
    sum           = 0;
    for (uint32_t i = 0; i < sample_length; i++)
    {
        if (adc_output[i] & ADC_SIGN_BIT)
        {
            adc_output[i] = (int16_t)(adc_output[i] & ADC_DATA_CLEAR);
        }
        else
        {
            adc_output[i] = (int16_t)(adc_output[i] | ADC_SIGN_BIT);
        }
        sum += (uint32_t)adc_output[i];
    }

    average      = (float)sum / (float)sample_length;
    last_voltage = (average / (float)ADC_MAX_OP_VALUE) * VREF_VALUE;

    printf("ADC Raw = %lu\r\n", (unsigned long)average);
    printf("ADC Voltage = %.3f V\r\n", (double)last_voltage);

    return last_voltage;
}

#endif /* !POWER_PLACEHOLDER_MODE */



